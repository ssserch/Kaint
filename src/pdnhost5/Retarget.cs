// Kaint: los complementos de Paint.NET 5.2 se compilan para .NET 11 y piden System.Runtime
// 11.0.0.0 y compañía; este proceso usa .NET 10, que no los da. Al cargarlos, sus referencias a la
// biblioteca de .NET se bajan a la versión de este runtime (como ModernAssembly.Patch del proceso de
// mono). Si un complemento usa algo que solo existe en .NET 11, falla ese efecto (MissingMethod...),
// y Kaint lo intenta con mono o Wine.

using System;
using System.Collections.Generic;
using System.IO;
using Mono.Cecil;

namespace Kaint.PdnHost5
{
    internal static class Retarget
    {
        private static readonly Version Runtime = new(Environment.Version.Major, 0, 0, 0);

        private static bool IsFramework(string name)
            => name is "netstandard" or "mscorlib" or "WindowsBase"
               || name.StartsWith("System.", StringComparison.Ordinal) || name == "System"
               || name.StartsWith("Microsoft.", StringComparison.Ordinal);

        // Los tipos del registro que da el sustituto de paint.rs (plugin-shims/Microsoft.Win32.Registry).
        private static readonly HashSet<string> RegistryTypes = new(StringComparer.Ordinal)
        {
            "Microsoft.Win32.Registry", "Microsoft.Win32.RegistryKey", "Microsoft.Win32.RegistryHive",
            "Microsoft.Win32.RegistryValueKind", "Microsoft.Win32.RegistryValueOptions", "Microsoft.Win32.RegistryView",
            "Microsoft.Win32.RegistryKeyPermissionCheck", "System.Security.AccessControl.RegistryRights",
            "System.Security.AccessControl.RegistrySecurity",
        };

        // Fuera de Windows, el registro de los complementos de .NET Framework: lo piden en mscorlib, que
        // lo reenvía a Microsoft.Win32.Registry, pero ese reenvío se resuelve en el contexto de .NET y da
        // el registro de verdad, que fuera de Windows no funciona (Registry.CurrentUser es null). Los
        // de BoltBait guardan ahí su submenú al cargarse, y FloydSteinbergDithering no cargaba
        // (NullReferenceException en SubmenuName; con mono sí). Con la referencia directa, el contexto
        // de los complementos les da el sustituto, que guarda las claves en su carpeta de ajustes.
        private static bool PointRegistryAtStandIn(ModuleDefinition module)
        {
            if (OperatingSystem.IsWindows())
                return false;
            AssemblyNameReference? registry = null;
            bool changed = false;
            foreach (TypeReference type in module.GetTypeReferences())
            {
                if (type.Scope is not AssemblyNameReference scope || scope.Name is not ("mscorlib" or "netstandard")
                    || !RegistryTypes.Contains(type.FullName))
                    continue;
                if (registry is null)
                {
                    foreach (AssemblyNameReference r in module.AssemblyReferences)
                        if (r.Name == "Microsoft.Win32.Registry")
                            registry = r;
                    if (registry is null)
                    {
                        registry = new AssemblyNameReference("Microsoft.Win32.Registry", new Version(4, 0, 0, 0));
                        module.AssemblyReferences.Add(registry);
                    }
                }
                type.Scope = registry;
                changed = true;
            }
            return changed;
        }

        // La imagen con las referencias cambiadas, o null si no hacía falta.
        public static byte[]? Apply(byte[] image)
        {
            try
            {
                using var module = ModuleDefinition.ReadModule(new MemoryStream(image), new ReaderParameters { ReadSymbols = false });
                bool changed = PointRegistryAtStandIn(module);
                foreach (AssemblyNameReference reference in module.AssemblyReferences)
                {
                    if (!IsFramework(reference.Name) || reference.Version is null || reference.Version.Major <= Runtime.Major)
                        continue;
                    // Solo las versiones de .NET (11.0.0.0...), no las de paquetes con otra numeración.
                    if (reference.Version.Minor != 0 || reference.Version.Build != 0)
                        continue;
                    reference.Version = Runtime;
                    changed = true;
                }
                if (!changed)
                    return null;
                using var outStream = new MemoryStream();
                module.Write(outStream);
                return outStream.ToArray();
            }
            catch (Exception)
            {
                return null;
            }
        }
    }
}
