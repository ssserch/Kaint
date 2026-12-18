// Kaint: proceso auxiliar que carga complementos de efectos de Paint.NET
// (.dll) y los ejecuta para Kaint (con mono en Linux, con .NET Framework en
// Windows).
//
// Protocolo: una petición JSON por línea en stdin y una respuesta JSON por
// línea en stdout. Antes de la respuesta de "render" pueden llegar líneas
// {"progress":n,"total":m}. Los píxeles viajan por memoria compartida
// (/dev/shm en Linux, con nombre en Windows) con el origen y luego el destino
// en BGRA de alfa directo: el mismo formato que las capas de Kaint y que
// ColorBgra, así que no hay conversión.

using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Globalization;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;
using PaintDotNet;
using PaintDotNet.Effects;
using PaintDotNet.IndirectUI;
using PaintDotNet.PropertySystem;

namespace Kaint.PdnHost
{
    internal sealed class LoadedEffect
    {
        public string AssemblyPath;
        public Type Type;
        public Effect Instance;
        // Último token aceptado en el diálogo propio del complemento.
        public EffectConfigToken DialogToken;
        // Usa uno de los diálogos estándar de Paint.NET 3 (Kaint lo muestra con el suyo).
        public bool Standard;
    }

    public static class Program
    {
        private const int ProtocolVersion = 1;

        private static readonly object outLock = new object();
        private static TextWriter output;
        private static readonly Dictionary<string, Assembly> assemblies = new Dictionary<string, Assembly>();
        private static readonly Dictionary<string, LoadedEffect> effects = new Dictionary<string, LoadedEffect>();
        private static readonly List<string> probeDirs = new List<string>();

        private static Thread renderThread;
        private static volatile Effect rendering;
        private static volatile bool cancelRequested;

        public static int Main(string[] args)
        {
            output = new StreamWriter(Console.OpenStandardOutput(), new UTF8Encoding(false));
            // Lo que escriban los complementos en la consola no debe romper el protocolo.
            Console.SetOut(Console.Error);
            AppDomain.CurrentDomain.AssemblyResolve += ResolveAssembly;
            if (OnWindows())
            {
                // Como Paint.NET al empezar: los diálogos propios de los complementos, con el
                // aspecto de Windows (antes de que se cree ninguna ventana).
                try
                {
                    Application.EnableVisualStyles();
                    Application.SetCompatibleTextRenderingDefault(false);
                }
                catch (Exception)
                {
                }
            }

            TextReader input = new StreamReader(Console.OpenStandardInput(), new UTF8Encoding(false));
            string line;
            while ((line = input.ReadLine()) != null)
            {
                if (line.Trim().Length == 0)
                    continue;
                Dictionary<string, object> request;
                try
                {
                    request = (Dictionary<string, object>)Json.Parse(line);
                }
                catch (Exception ex)
                {
                    Send(Error(L("Petición no válida: ", "Invalid request: ") + ex.Message));
                    continue;
                }
                string cmd = Json.Str(request, "cmd", "");
                if (cmd == "quit")
                    break;
                try
                {
                    Handle(cmd, request);
                }
                catch (Exception ex)
                {
                    // Lo que falle al describir el error tampoco debe cerrar el proceso.
                    string text;
                    try
                    {
                        text = Describe(ex);
                    }
                    catch (Exception)
                    {
                        text = ex.GetType().Name + ": " + ex.Message;
                    }
                    Send(Error(text));
                }
            }
            if (renderThread != null)
                renderThread.Join(2000);
            return 0;
        }

        private static void Handle(string cmd, Dictionary<string, object> request)
        {
            switch (cmd)
            {
                case "hello":
                    Dictionary<string, object> hello = Ok();
                    hello["protocol"] = ProtocolVersion;
                    hello["runtime"] = RuntimeVersion();
                    // Con qué se ejecuta (Kaint lo dice en KAINT_PDN_RUNTIME: OpenD2D o Wine; en
                    // Windows, nada) y si los complementos que llaman a Direct2D lo encuentran.
                    hello["system"] = Environment.GetEnvironmentVariable("KAINT_PDN_RUNTIME") ?? "Windows";
                    hello["direct2d"] = Direct2DStatus();
                    string openD2D = Environment.GetEnvironmentVariable("KAINT_OPEND2D_VERSION");
                    if (!string.IsNullOrEmpty(openD2D))
                        hello["opend2d"] = openD2D;
                    Send(hello);
                    break;
                case "inspect":
                    Send(Inspect(Json.Str(request, "path")));
                    break;
                case "render":
                    // Kaint no pide otro renderizado sin haber recibido la respuesta
                    // del anterior, pero el hilo puede seguir vivo un instante
                    // después de enviarla: se espera a que termine.
                    if (renderThread != null)
                        renderThread.Join();
                    cancelRequested = false;
                    renderThread = new Thread(() => Send(SafeRender(request)));
                    renderThread.IsBackground = true;
                    // Por debajo de lo normal (como Paint.NET): el cálculo no le quita el procesador
                    // a la interfaz de Kaint mientras se mueve un deslizador.
                    renderThread.Priority = ThreadPriority.BelowNormal;
                    renderThread.Start();
                    break;
                case "cancel":
                    // Sin respuesta: la da el renderizado al terminar.
                    cancelRequested = true;
                    Effect effect = rendering;
                    if (effect != null)
                        effect.SignalCancelRequest();
                    break;
                case "dialog":
                    Send(ShowDialog(request));
                    break;
                default:
                    Send(Error(L("Orden desconocida: ", "Unknown command: ") + cmd));
                    break;
            }
        }

        // --- Respuestas ---

        private static Dictionary<string, object> Ok()
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["ok"] = true;
            return r;
        }

        // Idioma de los mensajes: el de Kaint, que lo pasa en KAINT_LANG.
        private static readonly bool Spanish = Environment.GetEnvironmentVariable("KAINT_LANG") == "es";

        private static string L(string es, string en)
        {
            return Spanish ? es : en;
        }

        private static Dictionary<string, object> Error(string message)
        {
            Dictionary<string, object> r = new Dictionary<string, object>();
            r["ok"] = false;
            r["error"] = message;
            return r;
        }

        internal static void Send(object message)
        {
            string text = Json.Serialize(message);
            lock (outLock)
            {
                output.Write(text);
                output.Write('\n');
                output.Flush();
            }
        }

        private static string Describe(Exception ex)
        {
            while ((ex is TargetInvocationException || ex is TypeInitializationException) && ex.InnerException != null)
                ex = ex.InnerException;
            // Con KAINT_PDN_DEBUG, la traza completa en stderr (Kaint la deja pasar).
            if (!string.IsNullOrEmpty(Environment.GetEnvironmentVariable("KAINT_PDN_DEBUG")))
                Console.Error.WriteLine(ex.ToString());
            if (ex is DllNotFoundException && ex.Message.Contains("gdiplus"))
                return L("Falta libgdiplus (System.Drawing). Instala el paquete libgdiplus.",
                         "libgdiplus (System.Drawing) is missing. Install the libgdiplus package.");
            if (ex is InvalidProgramException || ex is MissingMethodException)
                return L("Usa partes de Paint.NET que la capa de compatibilidad no tiene (",
                         "It uses parts of Paint.NET that the compatibility layer does not have (")
                       + ex.Message.Split(new[] { '\n' })[0].Trim() + ").";
            return ex.GetType().Name + ": " + ex.Message;
        }

        // Direct2D: el de Windows, el de Wine o el de OpenD2D (mono lleva "d2d1.dll" a su libd2d1).
        [DllImport("d2d1.dll", EntryPoint = "D2D1CreateFactory")]
        private static extern int D2D1CreateFactory(int factoryType, ref Guid riid, IntPtr options, out IntPtr factory);

        // "ok" si se puede crear una fábrica de Direct2D (ID2D1Factory); si no, por qué.
        private static string Direct2DStatus()
        {
            try
            {
                Guid iid = new Guid("06152247-6f50-465a-9245-118bfd3b6007");
                IntPtr factory;
                int hr = D2D1CreateFactory(0, ref iid, IntPtr.Zero, out factory);
                if (hr != 0 || factory == IntPtr.Zero)
                    return "error 0x" + hr.ToString("x8");
                Marshal.Release(factory);
                return "ok";
            }
            catch (DllNotFoundException)
            {
                return "missing";
            }
            catch (EntryPointNotFoundException)
            {
                return "missing";
            }
            catch (Exception ex)
            {
                return ex.GetType().Name;
            }
        }

        private static string RuntimeVersion()
        {
            Type mono = Type.GetType("Mono.Runtime");
            if (mono != null)
            {
                MethodInfo name = mono.GetMethod("GetDisplayName", BindingFlags.NonPublic | BindingFlags.Static);
                if (name != null)
                    return "Mono " + name.Invoke(null, null);
            }
            return Environment.Version.ToString();
        }

        // --- Carga de ensamblados ---

        // Ensamblados de .NET moderno (Paint.NET 4.3+) cuyo contenido está en
        // otro ensamblado de mono: System.Drawing.Common y System.Drawing.Primitives
        // en System.Drawing, y System.Windows.Forms de cualquier versión.
        private static Assembly ModernEquivalent(string name)
        {
            switch (name)
            {
                case "System.Drawing.Common":
                case "System.Drawing.Primitives":
                case "System.Drawing":
                    return typeof(System.Drawing.Color).Assembly;
                case "System.Windows.Forms":
                case "System.Windows.Forms.Primitives":
                    return typeof(System.Windows.Forms.Form).Assembly;
                case "System.Private.CoreLib":
                case "Microsoft.Win32.Registry":
                    return typeof(object).Assembly;
                case "System.Private.Uri":
                    return typeof(Uri).Assembly;
                // Paint.NET 3 y 4 tenían PaintDotNet.SystemLayer.dll (Memory, Tracing...) y
                // PaintDotNet.Resources.dll (PdnResources) aparte; en la capa de compatibilidad
                // están en PaintDotNet.Core (los biseles de ObjectTools y SelectionTools usan
                // Memory.SetToZero).
                case "PaintDotNet.SystemLayer":
                case "PaintDotNet.SystemLayer.Native":
                case "PaintDotNet.Resources":
                    return typeof(PaintDotNet.Surface).Assembly;
            }
            return null;
        }

        private static readonly HashSet<string> resolving = new HashSet<string>();

        private static Assembly ResolveAssembly(object sender, ResolveEventArgs e)
        {
            string name = new AssemblyName(e.Name).Name;
            Assembly modern = ModernEquivalent(name);
            if (modern != null)
                return modern;
            List<string> dirs = new List<string>();
            dirs.Add(AppDomain.CurrentDomain.BaseDirectory);
            lock (probeDirs)
                dirs.AddRange(probeDirs);
            foreach (string dir in dirs)
            {
                string path = Path.Combine(dir, name + ".dll");
                if (File.Exists(path))
                    return Assembly.LoadFrom(path);
            }
            // Fachadas de .NET moderno (System.Collections 6.0...): la de mono
            // con el mismo nombre, sin pedir versión.
            if (name.StartsWith("System.") || name.StartsWith("Microsoft."))
            {
                lock (resolving)
                {
                    if (!resolving.Add(name))
                        return null;
                }
                try
                {
                    // En mono, la fachada del mismo nombre. En el .NET Framework las referencias de
                    // .NET moderno llegan sin clave (ModernAssembly): la de Windows con ese nombre
                    // o, si no la hay, Kaint.Runtime, que reenvía mscorlib, System y System.Core.
                    string[] candidates = {
                        name,
                        name + ", Version=4.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a",
                        name + ", Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089",
                    };
                    foreach (string candidate in candidates)
                    {
                        try
                        {
                            return Assembly.Load(candidate);
                        }
                        catch (Exception)
                        {
                        }
                    }
                    string facade = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "Kaint.Runtime.dll");
                    return File.Exists(facade) ? Assembly.LoadFrom(facade) : null;
                }
                finally
                {
                    lock (resolving)
                        resolving.Remove(name);
                }
            }
            return null;
        }

        private static void AddProbeDir(string dir)
        {
            lock (probeDirs)
            {
                if (!probeDirs.Contains(dir))
                    probeDirs.Add(dir);
                // Algunas colecciones guardan sus bibliotecas en subcarpetas (DspToolbox...).
                try
                {
                    foreach (string sub in Directory.GetDirectories(dir))
                        if (!probeDirs.Contains(sub))
                            probeDirs.Add(sub);
                }
                catch (Exception)
                {
                }
            }
        }

        private static Assembly LoadAssembly(string path)
        {
            path = Path.GetFullPath(path);
            Assembly asm;
            if (assemblies.TryGetValue(path, out asm))
                return asm;
            AddProbeDir(Path.GetDirectoryName(path));
            // Los de .NET moderno se cargan con los nombres de System.Drawing
            // corregidos (ver ModernAssembly); el resto, tal cual.
            byte[] patched = ModernAssembly.Patch(File.ReadAllBytes(path));
            asm = patched != null ? Assembly.Load(patched) : Assembly.LoadFrom(path);
            assemblies[path] = asm;
            return asm;
        }

        // Complementos compilados para .NET moderno (para explicar mejor sus errores).
        private static readonly HashSet<string> modernPlugins = new HashSet<string>();

        // Motivo por el que un ensamblado no puede funcionar en esta capa (o null).
        private static string Incompatibility(Assembly asm, out bool isPlugin)
        {
            bool usesModernRuntime = false;
            bool usesPdn5 = false;
            isPlugin = false;
            foreach (AssemblyName r in asm.GetReferencedAssemblies())
            {
                switch (r.Name)
                {
                    case "System.Runtime":
                    case "System.Private.CoreLib":
                    case "System.Drawing.Common":
                    case "netstandard":
                        usesModernRuntime = true;
                        break;
                    case "PaintDotNet.Effects":
                    case "PaintDotNet.Core":
                        isPlugin = true;
                        break;
                    case "PaintDotNet.Effects.Core":
                    case "PaintDotNet.Effects.Gpu":
                    case "PaintDotNet.Primitives":
                    case "PaintDotNet.Fundamentals":
                    case "PaintDotNet.ComponentModel":
                    case "PaintDotNet.Windows":
                    case "PaintDotNet.Windows.Core":
                    case "PaintDotNet.Framework":
                        isPlugin = true;
                        usesPdn5 = true;
                        break;
                }
            }
            // (Antes decía que esa API «no existe fuera de Windows», también en Windows: lo que pasa es
            // que esta capa, la del .NET Framework o mono, no la tiene; el sistema .NET sí.)
            if (usesPdn5)
                return L("Usa la API de efectos de Paint.NET 5 (Direct2D/GPU), que esta capa (.NET Framework o mono) no tiene: "
                             + "funciona con el sistema de complementos .NET de Kaint.",
                         "It uses the Paint.NET 5 effects API (Direct2D/GPU), which this layer (.NET Framework or mono) "
                             + "does not have: it works with Kaint's .NET plugin system.");
            // Los de .NET moderno con la API clásica (Paint.NET 4.3 y 4.4) se
            // intentan: mono resuelve casi todo con ModernEquivalent y sus fachadas.
            if (usesModernRuntime && isPlugin)
                modernPlugins.Add(asm.FullName);
            return null;
        }

        // --- Inspección ---

        private static Dictionary<string, object> Inspect(string path)
        {
            Dictionary<string, object> result = Ok();
            List<object> list = new List<object>();
            List<object> errors = new List<object>();
            result["effects"] = list;
            result["errors"] = errors;
            result["name"] = Path.GetFileNameWithoutExtension(path);

            Assembly asm;
            try
            {
                asm = LoadAssembly(path);
            }
            catch (BadImageFormatException)
            {
                result["library"] = true;
                errors.Add(L("No es un ensamblado .NET.", "It is not a .NET assembly."));
                return result;
            }

            bool isPlugin;
            string incompatible = Incompatibility(asm, out isPlugin);
            result["library"] = !isPlugin;
            ReadAssemblyInfo(asm, result);
            if (incompatible != null)
            {
                errors.Add(incompatible);
                return result;
            }
            if (!isPlugin)
                return result;

            Type[] types;
            bool fileTypePlugin = false;
            try
            {
                types = asm.GetTypes();
            }
            catch (ReflectionTypeLoadException ex)
            {
                types = ex.Types;
                Dictionary<string, bool> seen = new Dictionary<string, bool>();
                foreach (Exception le in ex.LoaderExceptions)
                {
                    fileTypePlugin = fileTypePlugin || IsFileTypeLoadError(le);
                    string msg = le == null ? "" : Describe(le);
                    if (le != null && !seen.ContainsKey(msg))
                    {
                        seen[msg] = true;
                        errors.Add(msg);
                    }
                }
            }

            // La información del ensamblado manda; la de los tipos solo completa.
            bool supportInfoRead = ReadSupportInfo(PluginSupportInfo.GetPluginSupportInfo(asm), result, true);
            foreach (Type type in types)
            {
                // Como Paint.NET, también los tipos no públicos (pyrochild...).
                if (type == null || type.IsAbstract || type.ContainsGenericParameters || !typeof(Effect).IsAssignableFrom(type))
                    continue;
                if (type.GetConstructor(BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic, null, Type.EmptyTypes, null) == null)
                    continue;
                try
                {
                    LoadedEffect le = new LoadedEffect();
                    le.AssemblyPath = Path.GetFullPath(path);
                    le.Type = type;
                    le.Instance = CreateEffect(type);
                    effects[EffectKey(le.AssemblyPath, type.FullName)] = le;
                    list.Add(DescribeEffect(le));
                    if (!supportInfoRead)
                        supportInfoRead = ReadSupportInfo(PluginSupportInfo.GetPluginSupportInfo(type), result, false);
                }
                catch (Exception ex)
                {
                    errors.Add(type.Name + ": " + Describe(ex));
                }
            }
            if (list.Count == 0)
            {
                if (fileTypePlugin)
                {
                    // Un formato de archivo (FileType), no efectos: se explica en vez de listar los
                    // tipos que no se pudieron cargar.
                    errors.Clear();
                    errors.Add(L("Es un complemento de formato de archivo de Paint.NET (FileType), no de efectos: Kaint no carga "
                                     + "formatos de Paint.NET, pero abre y guarda por sí mismo muchos formatos (Photoshop .psd incluido).",
                                 "It is a Paint.NET file type plugin (FileType), not an effect: Kaint does not load Paint.NET file "
                                     + "types, but it opens and saves many formats by itself (Photoshop .psd included)."));
                }
                else if (errors.Count == 0)
                {
                    // Sin efectos ni errores: una biblioteca de apoyo de otro complemento
                    // (Vandermotten.PaintDotNetEffects.dll, la de su sombra paralela). No se lista.
                    result["library"] = true;
                }
            }
            return result;
        }

        // Si el ensamblado define formatos de archivo de Paint.NET (FileType, IFileTypeFactory).
        private static bool IsFileTypeLoadError(Exception ex)
        {
            TypeLoadException tle = ex as TypeLoadException;
            string name = tle != null ? tle.TypeName : (ex == null ? "" : ex.Message);
            return name != null && (name.Contains("PaintDotNet.FileType") || name.Contains("PaintDotNet.IFileTypeFactory")
                                    || name.Contains("PaintDotNet.SaveConfigToken") || name.Contains("PaintDotNet.SaveConfigWidget"));
        }

        private static T Attr<T>(Assembly asm) where T : Attribute
        {
            try
            {
                object[] list = asm.GetCustomAttributes(typeof(T), false);
                return list.Length > 0 ? (T)list[0] : null;
            }
            catch (Exception)
            {
                return null;
            }
        }

        private static void ReadAssemblyInfo(Assembly asm, Dictionary<string, object> result)
        {
            AssemblyName an = asm.GetName();
            result["version"] = an.Version == null ? "" : an.Version.ToString();
            // Uno a uno: pedirlos todos crearía también los de .NET moderno
            // (SupportedOSPlatformAttribute...), que mono no tiene.
            AssemblyTitleAttribute title = Attr<AssemblyTitleAttribute>(asm);
            if (title != null && title.Title.Length > 0)
                result["name"] = title.Title;
            AssemblyProductAttribute product = Attr<AssemblyProductAttribute>(asm);
            if (product != null && product.Product.Length > 0)
                result["product"] = product.Product;
            AssemblyCompanyAttribute company = Attr<AssemblyCompanyAttribute>(asm);
            if (company != null)
                result["author"] = company.Company;
            AssemblyCopyrightAttribute copyright = Attr<AssemblyCopyrightAttribute>(asm);
            if (copyright != null)
                result["copyright"] = copyright.Copyright;
            AssemblyDescriptionAttribute description = Attr<AssemblyDescriptionAttribute>(asm);
            if (description != null)
                result["description"] = description.Description;
        }

        private static bool ReadSupportInfo(IPluginSupportInfo info, Dictionary<string, object> result, bool includeName)
        {
            if (info == null)
                return false;
            try
            {
                if (includeName && !string.IsNullOrEmpty(info.DisplayName))
                    result["name"] = info.DisplayName;
                if (!string.IsNullOrEmpty(info.Author))
                    result["author"] = info.Author;
                if (!string.IsNullOrEmpty(info.Copyright))
                    result["copyright"] = info.Copyright;
                if (info.Version != null)
                    result["version"] = info.Version.ToString();
                if (info.WebsiteUri != null)
                    result["website"] = info.WebsiteUri.ToString();
            }
            catch (Exception)
            {
            }
            return true;
        }

        private static string EffectKey(string assemblyPath, string typeName)
        {
            return assemblyPath + "|" + typeName;
        }

        // Imagen de origen provisional mientras no hay una de verdad: algunos
        // complementos la usan al crear su interfaz (miniatura del centro).
        private static Surface placeholder;

        private static Effect CreateEffect(Type type)
        {
            Effect effect = (Effect)Activator.CreateInstance(type, true);
            effect.Services = Services.Instance;
            if (placeholder == null)
            {
                placeholder = new Surface(160, 120);
                placeholder.Clear(ColorBgra.FromBgra(200, 200, 200, 255));
            }
            effect.EnvironmentParameters = new EffectEnvironmentParameters(ColorBgra.Black, ColorBgra.White, 2.0f,
                new PdnRegion(placeholder.Bounds), placeholder);
            return effect;
        }

        private static string EffectKind(Effect effect)
        {
            if (effect is PropertyBasedEffect)
                return "properties";
            return effect.CheckForEffectFlags(EffectFlags.Configurable) ? "dialog" : "none";
        }

        // Los controles del diálogo estándar de Paint.NET 3 que crea el efecto (una, dos o tres
        // cantidades, el ángulo), o null si su diálogo es propio. Kaint los muestra con su diálogo.
        private static IList<KaintStandardParam> StandardParams(Effect effect)
        {
            try
            {
                using (EffectConfigDialog dialog = effect.CreateConfigDialog())
                {
                    IKaintStandardDialog standard = dialog as IKaintStandardDialog;
                    return standard == null ? null : standard.KaintDescribe();
                }
            }
            catch (Exception)
            {
                return null;
            }
        }

        private static List<object> DescribeStandard(IList<KaintStandardParam> list)
        {
            List<object> result = new List<object>();
            foreach (KaintStandardParam p in list)
            {
                Dictionary<string, object> d = new Dictionary<string, object>();
                d["name"] = p.Name;
                d["label"] = string.IsNullOrEmpty(p.Label) ? p.Name : p.Label;
                d["description"] = "";
                d["control"] = p.Control ?? "";
                d["readOnly"] = false;
                d["hidden"] = false;
                d["type"] = p.Type;
                d["min"] = p.Minimum;
                d["max"] = p.Maximum;
                if (p.Type == "int")
                    d["default"] = (int)Math.Round(p.Default);
                else
                    d["default"] = p.Default;
                d["decimals"] = 0;
                result.Add(d);
            }
            return result;
        }

        private static Dictionary<string, object> DescribeEffect(LoadedEffect le)
        {
            Effect effect = le.Instance;
            Dictionary<string, object> d = new Dictionary<string, object>();
            d["id"] = le.Type.FullName;
            d["name"] = effect.Name;
            d["subMenu"] = effect.SubMenuName;
            d["adjustment"] = effect.Category == EffectCategory.Adjustment;
            d["hidden"] = effect.Category == EffectCategory.DoNotDisplay;
            d["kind"] = EffectKind(effect);
            d["singleThreaded"] = effect.CheckForEffectFlags(EffectFlags.SingleThreaded);
            d["singleRenderCall"] = effect.CheckForEffectFlags(EffectFlags.SingleRenderCall);
            try
            {
                if (effect.Image != null)
                {
                    using (MemoryStream ms = new MemoryStream())
                    {
                        effect.Image.Save(ms, ImageFormat.Png);
                        d["icon"] = Convert.ToBase64String(ms.ToArray());
                    }
                }
            }
            catch (Exception)
            {
            }

            PropertyBasedEffect pbe = effect as PropertyBasedEffect;
            if (pbe != null)
                Schema.Describe(pbe, d);
            else if ((string)d["kind"] == "dialog")
            {
                IList<KaintStandardParam> standard = StandardParams(effect);
                if (standard != null && standard.Count > 0)
                {
                    d["kind"] = "standard";
                    d["params"] = DescribeStandard(standard);
                    d["rules"] = new List<object>();
                    le.Standard = true;
                }
            }
            return d;
        }

        // --- Renderizado ---

        private static LoadedEffect FindEffect(Dictionary<string, object> request)
        {
            string path = Path.GetFullPath(Json.Str(request, "path"));
            string id = Json.Str(request, "effect");
            LoadedEffect le;
            if (effects.TryGetValue(EffectKey(path, id), out le))
                return le;
            Assembly asm = LoadAssembly(path);
            Type type = asm.GetType(id, true);
            le = new LoadedEffect();
            le.AssemblyPath = path;
            le.Type = type;
            le.Instance = CreateEffect(type);
            effects[EffectKey(path, id)] = le;
            return le;
        }

        private static ColorBgra ColorFrom(Dictionary<string, object> request, string key, ColorBgra def)
        {
            object v;
            if (!request.TryGetValue(key, out v) || v == null)
                return def;
            return ColorBgra.FromUInt32((uint)Convert.ToDouble(v, CultureInfo.InvariantCulture));
        }

        private static List<ColorBgra> PaletteFrom(Dictionary<string, object> request)
        {
            List<ColorBgra> colors = new List<ColorBgra>();
            List<object> list = Json.List(request, "palette");
            if (list != null)
                foreach (object v in list)
                    colors.Add(ColorBgra.FromUInt32((uint)Convert.ToDouble(v, CultureInfo.InvariantCulture)));
            return colors;
        }

        private static Rectangle RectFrom(Dictionary<string, object> request, string key, Rectangle def)
        {
            List<object> r = Json.List(request, key);
            if (r == null || r.Count != 4)
                return def;
            return new Rectangle(Convert.ToInt32(r[0]), Convert.ToInt32(r[1]), Convert.ToInt32(r[2]), Convert.ToInt32(r[3]));
        }

        // Memoria compartida con el origen y el destino: un archivo de /dev/shm en Linux o una
        // memoria con nombre ("Local\\...") en Windows.
        private sealed unsafe class SharedPixels
            : IDisposable
        {
            private MemoryMappedFile file;
            private MemoryMappedViewAccessor view;
            private byte* pointer;
            public Surface Source;
            public Surface Destination;

            public SharedPixels(string path, int width, int height)
            {
                long bytes = (long)width * height * 4;
                this.file = path.StartsWith("Local\\", StringComparison.Ordinal)
                    ? MemoryMappedFile.OpenExisting(path, MemoryMappedFileRights.ReadWrite)
                    : MemoryMappedFile.CreateFromFile(path, FileMode.Open, null, 0, MemoryMappedFileAccess.ReadWrite);
                this.view = this.file.CreateViewAccessor(0, bytes * 2, MemoryMappedFileAccess.ReadWrite);
                this.view.SafeMemoryMappedViewHandle.AcquirePointer(ref this.pointer);
                byte* start = this.pointer + this.view.PointerOffset;
                this.Source = Surface.KaintWrap(width, height, width * 4, new IntPtr(start));
                this.Destination = Surface.KaintWrap(width, height, width * 4, new IntPtr(start + bytes));
            }

            public void Dispose()
            {
                if (this.Source != null)
                    this.Source.Dispose();
                if (this.Destination != null)
                    this.Destination.Dispose();
                if (this.pointer != null)
                    this.view.SafeMemoryMappedViewHandle.ReleasePointer();
                this.pointer = null;
                this.view.Dispose();
                this.file.Dispose();
            }
        }

        private static Dictionary<string, object> SafeRender(Dictionary<string, object> request)
        {
            try
            {
                return Render(request);
            }
            catch (Exception ex)
            {
                return Error(Describe(ex));
            }
            finally
            {
                rendering = null;
            }
        }

        private static EffectConfigToken CreateToken(LoadedEffect le, Dictionary<string, object> request, SharedPixels pixels, Rectangle roi)
        {
            Effect effect = le.Instance;
            PropertyBasedEffect pbe = effect as PropertyBasedEffect;
            if (pbe != null)
            {
                PropertyCollection props = pbe.CreatePropertyCollection();
                object values;
                if (request.TryGetValue("values", out values) && values is Dictionary<string, object>)
                    Schema.Apply(props, (Dictionary<string, object>)values);
                return new PropertyBasedEffectConfigToken(props);
            }
            if (!effect.CheckForEffectFlags(EffectFlags.Configurable))
                return null;
            object standardValues;
            bool hasValues = request.TryGetValue("values", out standardValues) && standardValues is Dictionary<string, object>;
            if (le.DialogToken != null && !(le.Standard && hasValues))
                return (EffectConfigToken)le.DialogToken.Clone();
            // Sin diálogo previo: el token inicial que crea el propio diálogo (o, con los diálogos
            // estándar, el de los valores elegidos en el de Kaint).
            using (EffectConfigDialog dialog = effect.CreateConfigDialog())
            {
                dialog.Effect = effect;
                dialog.EffectSourceSurface = pixels.Source;
                dialog.Selection = new PdnRegion(roi);
                IKaintStandardDialog standard = dialog as IKaintStandardDialog;
                if (standard != null && hasValues)
                {
                    le.Standard = true;
                    return standard.KaintCreateToken((Dictionary<string, object>)standardValues);
                }
                return dialog.EffectToken == null ? null : (EffectConfigToken)dialog.EffectToken.Clone();
            }
        }

        private static Dictionary<string, object> Render(Dictionary<string, object> request)
        {
            LoadedEffect le = FindEffect(request);
            Effect effect = le.Instance;
            int width = (int)Json.Num(request, "width");
            int height = (int)Json.Num(request, "height");
            Rectangle bounds = new Rectangle(0, 0, width, height);
            Rectangle roi = Rectangle.Intersect(bounds, RectFrom(request, "roi", bounds));
            if (roi.Width <= 0 || roi.Height <= 0)
                return Ok();

            using (SharedPixels pixels = new SharedPixels(Json.Str(request, "shm"), width, height))
            {
                // El destino empieza como copia del origen: lo que el efecto no toque queda igual.
                pixels.Destination.CopySurface(pixels.Source, roi.Location, roi);

                Services.Instance.SetCurrentPalette(PaletteFrom(request));
                effect.EnvironmentParameters = new EffectEnvironmentParameters(
                    ColorFrom(request, "primary", ColorBgra.Black),
                    ColorFrom(request, "secondary", ColorBgra.White),
                    (float)Json.Num(request, "brushWidth", 2),
                    new PdnRegion(roi),
                    pixels.Source);

                EffectConfigToken token = CreateToken(le, request, pixels, roi);
                effect.KaintResetCancel();
                rendering = effect;
                if (cancelRequested)
                    effect.SignalCancelRequest();

                using (RenderArgs dstArgs = new RenderArgs(pixels.Destination))
                using (RenderArgs srcArgs = new RenderArgs(pixels.Source))
                {
                    effect.SetRenderInfo(token, dstArgs, srcArgs);
                    if (effect.CheckForEffectFlags(EffectFlags.SingleRenderCall))
                    {
                        // Como Paint.NET: toda la selección de una vez (algunos
                        // procesan columnas enteras y fallan con franjas).
                        effect.Render(token, dstArgs, srcArgs, new Rectangle[] { roi }, 0, 1);
                    }
                    else
                    {
                        Rectangle[] strips = Strips(roi, effect);
                        int threads = effect.CheckForEffectFlags(EffectFlags.SingleThreaded) ? 1 : Math.Max(1, Environment.ProcessorCount);
                        RunStrips(effect, token, dstArgs, srcArgs, strips, Math.Min(threads, strips.Length), () => cancelRequested, true);
                    }
                }
            }
            if (cancelRequested)
            {
                Dictionary<string, object> r = Error("Cancelado");
                r["cancelled"] = true;
                return r;
            }
            return Ok();
        }

        // Franjas horizontales como el reparto en mosaicos de Paint.NET.
        private static Rectangle[] Strips(Rectangle roi, Effect effect)
        {
            int count = effect.CheckForEffectFlags(EffectFlags.SingleThreaded) ? Math.Min(roi.Height, 16) : Math.Min(roi.Height, Math.Max(1, Environment.ProcessorCount) * 8);
            count = Math.Max(1, count);
            Rectangle[] strips = new Rectangle[count];
            for (int i = 0; i < count; ++i)
            {
                int y0 = roi.Top + (int)((long)roi.Height * i / count);
                int y1 = roi.Top + (int)((long)roi.Height * (i + 1) / count);
                strips[i] = new Rectangle(roi.Left, y0, roi.Width, y1 - y0);
            }
            return strips;
        }

        // 'stop' dice si hay que dejarlo (cancelado); 'report', si se envía el progreso a Kaint (la
        // vista previa del diálogo propio no lo envía).
        private static void RunStrips(Effect effect, EffectConfigToken token, RenderArgs dstArgs, RenderArgs srcArgs, Rectangle[] strips, int threadCount,
                                      Func<bool> stop, bool report)
        {
            int next = -1;
            int done = 0;
            Exception failure = null;
            long lastReport = 0;
            System.Diagnostics.Stopwatch clock = System.Diagnostics.Stopwatch.StartNew();
            ThreadStart work = () =>
            {
                while (!stop() && failure == null)
                {
                    int i = Interlocked.Increment(ref next);
                    if (i >= strips.Length)
                        break;
                    try
                    {
                        effect.Render(token, dstArgs, srcArgs, strips, i, 1);
                    }
                    catch (Exception ex)
                    {
                        Interlocked.CompareExchange(ref failure, ex, null);
                        break;
                    }
                    int n = Interlocked.Increment(ref done);
                    long now = clock.ElapsedMilliseconds;
                    long last = Interlocked.Read(ref lastReport);
                    if (report && now - last >= 100 && Interlocked.CompareExchange(ref lastReport, now, last) == last)
                    {
                        Dictionary<string, object> progress = new Dictionary<string, object>();
                        progress["progress"] = n;
                        progress["total"] = strips.Length;
                        Send(progress);
                    }
                }
            };
            // La primera franja, sola: muchos complementos preparan cosas en su primera llamada a
            // Render sin protegerlas (Film de pyrochild crea ahí su capa de grano y la desecha si
            // cambió algo), y con varios hilos a la vez una la borraba mientras otra la usaba.
            if (strips.Length > 1 && threadCount > 1 && !stop())
            {
                next = 0;
                try
                {
                    effect.Render(token, dstArgs, srcArgs, strips, 0, 1);
                    done = 1;
                }
                catch (Exception ex)
                {
                    failure = ex;
                }
            }
            Thread[] workers = new Thread[failure == null ? threadCount - 1 : 0];
            for (int i = 0; i < workers.Length; ++i)
            {
                workers[i] = new Thread(work);
                workers[i].Priority = ThreadPriority.BelowNormal;
                workers[i].IsBackground = true;
                workers[i].Start();
            }
            work();
            foreach (Thread t in workers)
                t.Join();
            if (failure != null)
                throw failure;
        }

        // --- Diálogos propios de los complementos (WinForms de mono) ---

        // Windows de verdad (ni mono ni Wine): Kaint solo pone KAINT_PDN_RUNTIME fuera de Windows.
        private static bool OnWindows()
        {
            return Environment.OSVersion.Platform == PlatformID.Win32NT
                && string.IsNullOrEmpty(Environment.GetEnvironmentVariable("KAINT_PDN_RUNTIME"));
        }

        // En Windows, WinForms necesita un hilo STA, como el de la interfaz de Paint.NET (OLE:
        // diálogos de abrir y guardar, portapapeles, arrastrar y soltar...), y el principal de este
        // proceso no lo es: el diálogo va en un hilo propio y se espera a que se cierre (mientras,
        // como antes, no se atienden otras peticiones).
        private static Dictionary<string, object> ShowDialog(Dictionary<string, object> request)
        {
            if (!OnWindows() || Thread.CurrentThread.GetApartmentState() == ApartmentState.STA)
                return ShowDialogHere(request);
            Dictionary<string, object> result = null;
            Thread ui = new Thread(() =>
            {
                try
                {
                    result = ShowDialogHere(request);
                }
                catch (Exception ex)
                {
                    string text;
                    try
                    {
                        text = Describe(ex);
                    }
                    catch (Exception)
                    {
                        text = ex.GetType().Name + ": " + ex.Message;
                    }
                    result = Error(text);
                }
            });
            ui.SetApartmentState(ApartmentState.STA);
            ui.IsBackground = true;
            ui.Start();
            ui.Join();
            return result ?? Error(L("El diálogo del complemento se cerró sin responder.", "The plugin's dialog closed without an answer."));
        }

        private static Dictionary<string, object> ShowDialogHere(Dictionary<string, object> request)
        {
            LoadedEffect le = FindEffect(request);
            Effect effect = le.Instance;
            int width = (int)Json.Num(request, "width");
            int height = (int)Json.Num(request, "height");
            Rectangle bounds = new Rectangle(0, 0, width, height);
            Rectangle roi = Rectangle.Intersect(bounds, RectFrom(request, "roi", bounds));
            // X11 solo hace falta fuera de Windows (mono y Wine); en Windows, WinForms usa las
            // ventanas del sistema y DISPLAY no existe: con esta comprobación no se abría ninguno.
            if (!OnWindows() && string.IsNullOrEmpty(Environment.GetEnvironmentVariable("DISPLAY")))
            {
                // En Flatpak, X11 solo llega si se da el permiso a mano.
                string flatpak = Environment.GetEnvironmentVariable("FLATPAK_ID");
                if (!string.IsNullOrEmpty(flatpak))
                    return Error(L("El diálogo de este complemento usa WinForms y necesita X11 (XWayland). "
                                       + "Para permitirlo, ejecuta: flatpak override --user --socket=x11 " + flatpak,
                                   "This plugin's dialog uses WinForms and needs X11 (XWayland). "
                                       + "To allow it, run: flatpak override --user --socket=x11 " + flatpak));
                return Error(L("El diálogo de este complemento usa WinForms y necesita X11 (XWayland).",
                               "This plugin's dialog uses WinForms and needs X11 (XWayland)."));
            }

            PrepareEffectsFolder();
            // Si de un diálogo anterior quedó alguna ventana, fuera antes de abrir otro.
            CloseStrayForms(null);
            Application.DoEvents();
            Dictionary<string, object> reply;
            using (SharedPixels pixels = new SharedPixels(Json.Str(request, "shm"), width, height))
            {
                Services.Instance.SetCurrentPalette(PaletteFrom(request));
                effect.EnvironmentParameters = new EffectEnvironmentParameters(
                    ColorFrom(request, "primary", ColorBgra.Black),
                    ColorFrom(request, "secondary", ColorBgra.White),
                    (float)Json.Num(request, "brushWidth", 2),
                    new PdnRegion(roi),
                    pixels.Source);
                bool wantsPreview = Json.Bool(request, "preview", false);
                using (EffectConfigDialog dialog = effect.CreateConfigDialog())
                using (DialogPreview preview = wantsPreview ? new DialogPreview(effect, pixels, roi) : null)
                {
                    if (dialog == null)
                        return Error(L("El complemento no tiene diálogo.", "The plugin has no dialog."));
                    dialog.Effect = effect;
                    dialog.EffectSourceSurface = pixels.Source;
                    dialog.Selection = new PdnRegion(roi);
                    if (le.DialogToken != null)
                        dialog.EffectToken = (EffectConfigToken)le.DialogToken.Clone();
                    string title = Json.Str(request, "title");
                    if (!string.IsNullOrEmpty(title))
                        dialog.Text = title;
                    dialog.StartPosition = FormStartPosition.CenterScreen;
                    dialog.TopMost = true;
                    // Como en Paint.NET: cada cambio en el diálogo se ve en la imagen (al abrirlo,
                    // OnLoad ya avisa con el token inicial).
                    if (preview != null)
                        dialog.EffectTokenChanged += (sender, e) =>
                        {
                            EffectConfigToken token = dialog.EffectToken;
                            preview.Request(token == null ? null : (EffectConfigToken)token.Clone());
                        };
                    if (Type.GetType("Mono.Runtime") != null)
                        dialog.Load += (sender, e) => MonoFormFixes.Apply(dialog);
                    if (OnWindows())
                        KeepInFront(dialog);
                    DialogResult result = dialog.ShowDialog();
                    // Con mono (X11), la orden de ocultar la ventana se queda en la cola hasta que se
                    // vuelve a atender a X: mientras se espera a que pare la vista previa (un efecto
                    // que tarda en cancelarse, una imagen grande...), la ventana seguía en pantalla,
                    // congelada, como si no se cerrara. Se oculta ya.
                    dialog.Hide();
                    // Las ventanas que abrió el complemento desde la suya (selectores de color, ayudas,
                    // vistas aparte...) sin dueño se quedaban en pantalla después de cerrarla, sobre
                    // todo con .NET, que deja este proceso abierto solo para las ventanas: se cierran
                    // con ella.
                    CloseStrayForms(dialog);
                    Application.DoEvents();
                    Dictionary<string, object> r = Ok();
                    r["accepted"] = result == DialogResult.OK;
                    if (result == DialogResult.OK && dialog.EffectToken != null)
                        le.DialogToken = (EffectConfigToken)dialog.EffectToken.Clone();
                    reply = r;
                }
            }
            // Ya liberada la ventana del complemento: lo que haya quedado, también fuera, y que X se
            // entere ya (este proceso se queda esperando la siguiente orden sin atender a X).
            CloseStrayForms(null);
            Application.DoEvents();
            return reply;
        }

        // Cierra todas las ventanas abiertas menos 'keep' (la del complemento, que se libera aparte).
        // Además de Application.OpenForms, con mono se miran todas las ventanas que tiene su
        // controlador de X11 (Hwnd.windows): algunos complementos (Random Effect) abren ventanas que
        // no salen en OpenForms y se quedaban en pantalla al cerrar la suya.
        private static void CloseStrayForms(Form keep)
        {
            // Solo las que se ven y no son de WinForms: cerrar sus ventanas ocultas internas (la de
            // aparcar controles y otras) dejaba el siguiente diálogo sin responder a los clics
            // (Random Effect no dejaba pulsar Aceptar ni ningún otro botón).
            Func<Form, bool> stray = f => f != null && f != keep && f.Visible
                && !(f.GetType().Namespace ?? "").StartsWith("System.Windows.Forms", StringComparison.Ordinal);
            List<Form> open = new List<Form>();
            foreach (Form f in Application.OpenForms)
                if (stray(f) && !open.Contains(f))
                    open.Add(f);
            try
            {
                Type hwnd = typeof(Form).Assembly.GetType("System.Windows.Forms.Hwnd");
                FieldInfo field = hwnd == null ? null : hwnd.GetField("windows", BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public);
                System.Collections.IDictionary windows = field == null ? null : field.GetValue(null) as System.Collections.IDictionary;
                PropertyInfo handleProp = hwnd == null ? null : hwnd.GetProperty("Handle", BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public);
                if (windows != null && handleProp != null)
                {
                    List<object> all = new List<object>();
                    lock (windows.SyncRoot)
                        foreach (object w in windows.Values)
                            all.Add(w);
                    foreach (object w in all)
                    {
                        Control c = Control.FromHandle((IntPtr)handleProp.GetValue(w, null));
                        Form f = c == null ? null : c.FindForm() ?? c as Form;
                        if (stray(f) && f.TopLevel && !open.Contains(f))
                            open.Add(f);
                    }
                }
            }
            catch (Exception)
            {
            }
            foreach (Form f in open)
            {
                try
                {
                    f.Hide();
                    f.Close();
                    f.Dispose();
                }
                catch (Exception)
                {
                }
            }
        }

        // Windows: el diálogo, delante de Kaint al abrirse (Kaint le deja pasar al frente con
        // AllowSetForegroundWindow), y también las ventanas que el complemento abre por su cuenta
        // mientras tanto: Random Effect muestra el diálogo del efecto elegido con Show(), sin
        // TopMost, y salía detrás de la ventana de Kaint.
        private static void KeepInFront(Form dialog)
        {
            System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer();
            timer.Interval = 100;
            timer.Tick += (sender, e) =>
            {
                try
                {
                    List<Form> open = new List<Form>();
                    foreach (Form f in Application.OpenForms)
                        open.Add(f);
                    foreach (Form f in open)
                        if (f != dialog && !f.IsDisposed && f.Visible && !f.TopMost)
                        {
                            f.TopMost = true;
                            f.BringToFront();
                        }
                }
                catch (Exception)
                {
                }
            };
            dialog.Shown += (sender, e) =>
            {
                dialog.Activate();
                dialog.BringToFront();
                timer.Start();
            };
            dialog.FormClosed += (sender, e) => timer.Dispose();
        }

        private static bool effectsFolderReady;

        // Como en Paint.NET, la carpeta Effects junto al programa tiene los complementos: algunos
        // la recorren desde su diálogo (Random Effect de pyrochild elige allí un efecto al azar).
        // Kaint ejecuta este proceso desde una copia en la caché del usuario (en Windows, desde su
        // carpeta, bin\pdnbridge) y pasa los complementos activados en KAINT_PDN_EFFECTS; se copian
        // la primera vez que se abre un diálogo propio (los de .NET moderno, ya corregidos, como
        // los carga Kaint).
        private static void PrepareEffectsFolder()
        {
            if (effectsFolderReady)
                return;
            effectsFolderReady = true;
            string list = Environment.GetEnvironmentVariable("KAINT_PDN_EFFECTS");
            if (string.IsNullOrEmpty(list))
                return;
            try
            {
                string folder = Path.Combine(Path.GetDirectoryName(Assembly.GetEntryAssembly().Location), "Effects");
                Directory.CreateDirectory(folder);
                foreach (string old in Directory.GetFiles(folder))
                {
                    try
                    {
                        File.Delete(old);
                    }
                    catch (Exception)
                    {
                    }
                }
                HashSet<string> names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
                // (Split con un char[]: Split(char) solo está en mono y en .NET moderno; con el .NET
                // Framework de Wine faltaba el método y se cerraba el proceso.)
                foreach (string line in list.Split(new[] { '\n' }))
                {
                    string path = line.Trim();
                    if (path.Length == 0 || !File.Exists(path) || !names.Add(Path.GetFileName(path)))
                        continue;
                    try
                    {
                        AddProbeDir(Path.GetDirectoryName(Path.GetFullPath(path)));
                        byte[] data = File.ReadAllBytes(path);
                        byte[] patched = ModernAssembly.Patch(data);
                        File.WriteAllBytes(Path.Combine(folder, Path.GetFileName(path)), patched ?? data);
                    }
                    catch (Exception)
                    {
                    }
                }
            }
            catch (Exception)
            {
                // Sin la carpeta, esos complementos solo ven los efectos integrados.
            }
        }

        // Vista previa en el lienzo de Kaint mientras está abierto el diálogo propio de un
        // complemento, como en Paint.NET: cada token nuevo se calcula en otro hilo sobre una copia
        // (el anterior se cancela) y, al terminar, pasa a la mitad de destino de la memoria
        // compartida y se avisa con {"preview":n}; Kaint la copia y la muestra.
        private sealed class DialogPreview
            : IDisposable
        {
            private readonly Effect effect;
            private readonly SharedPixels pixels;
            private readonly Rectangle roi;
            private readonly Surface scratch;
            // Su propia copia del origen: si un complemento tarda más de lo que se le espera al cerrar
            // el diálogo, la memoria compartida ya no existe y no la debe leer.
            private readonly Surface source;
            private readonly object sync = new object();
            private readonly Thread thread;
            private EffectConfigToken pending;
            private bool hasPending;
            private bool disposed;
            private volatile bool cancel;
            private int sequence;

            public DialogPreview(Effect effect, SharedPixels pixels, Rectangle roi)
            {
                this.effect = effect;
                this.pixels = pixels;
                this.roi = roi;
                this.scratch = new Surface(pixels.Source.Width, pixels.Source.Height);
                this.source = pixels.Source.Clone();
                this.thread = new Thread(Loop);
                this.thread.IsBackground = true;
                this.thread.Priority = ThreadPriority.BelowNormal;
                this.thread.Start();
            }

            public void Request(EffectConfigToken token)
            {
                lock (this.sync)
                {
                    this.pending = token;
                    this.hasPending = true;
                    this.cancel = true;
                    Monitor.Pulse(this.sync);
                }
                this.effect.SignalCancelRequest();
            }

            private void Loop()
            {
                while (true)
                {
                    EffectConfigToken token;
                    lock (this.sync)
                    {
                        while (!this.hasPending && !this.disposed)
                            Monitor.Wait(this.sync);
                        if (this.disposed)
                            return;
                        token = this.pending;
                        this.hasPending = false;
                        this.cancel = false;
                    }
                    if (token == null && this.effect.CheckForEffectFlags(EffectFlags.Configurable))
                        continue;
                    try
                    {
                        this.scratch.CopySurface(this.source, this.roi.Location, this.roi);
                        this.effect.KaintResetCancel();
                        using (RenderArgs dstArgs = new RenderArgs(this.scratch))
                        using (RenderArgs srcArgs = new RenderArgs(this.source))
                        {
                            this.effect.SetRenderInfo(token, dstArgs, srcArgs);
                            if (this.effect.CheckForEffectFlags(EffectFlags.SingleRenderCall))
                                this.effect.Render(token, dstArgs, srcArgs, new Rectangle[] { this.roi }, 0, 1);
                            else
                            {
                                Rectangle[] strips = Strips(this.roi, this.effect);
                                int threads = this.effect.CheckForEffectFlags(EffectFlags.SingleThreaded) ? 1 : Math.Max(1, Environment.ProcessorCount);
                                RunStrips(this.effect, token, dstArgs, srcArgs, strips, Math.Min(threads, strips.Length), () => this.cancel, false);
                            }
                        }
                    }
                    catch (Exception)
                    {
                        // Una vista previa que falla no se muestra (al aceptar, el error se ve).
                        continue;
                    }
                    // A la memoria compartida solo mientras el diálogo sigue abierto (Dispose lo cambia
                    // con el mismo cerrojo), y nada de esto puede cerrar el proceso.
                    try
                    {
                        lock (this.sync)
                        {
                            if (this.cancel || this.disposed)
                                continue;
                            this.pixels.Destination.CopySurface(this.scratch, this.roi.Location, this.roi);
                            Dictionary<string, object> message = new Dictionary<string, object>();
                            message["preview"] = ++this.sequence;
                            Send(message);
                        }
                    }
                    catch (Exception)
                    {
                    }
                }
            }

            public void Dispose()
            {
                lock (this.sync)
                {
                    this.disposed = true;
                    this.cancel = true;
                    Monitor.Pulse(this.sync);
                }
                this.effect.SignalCancelRequest();
                // Un complemento que no atiende la cancelación puede tardar: se espera un tiempo
                // razonable (después ya no se usa nada de esto).
                // Si sigue calculando, termina con sus propias copias (no se liberan aquí).
                if (this.thread.Join(30000))
                {
                    this.scratch.Dispose();
                    this.source.Dispose();
                }
                this.effect.KaintResetCancel();
            }
        }
    }
}
