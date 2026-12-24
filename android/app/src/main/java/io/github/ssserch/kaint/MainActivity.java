package io.github.ssserch.kaint;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Intent;
import android.content.UriPermission;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.util.Base64;
import android.view.WindowInsets;
import android.webkit.JavascriptInterface;
import android.webkit.MimeTypeMap;
import android.webkit.ValueCallback;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.view.View;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import android.widget.Toast;
import android.window.OnBackInvokedDispatcher;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Kaint.APK: la versión web de Kaint (KaintHTML) dentro de un WebView.
 *
 * La web va en los recursos de la aplicación (assets/www) y se sirve como
 * https://appassets.androidplatform.net/www/, un origen seguro (los módulos de JavaScript, los
 * Web Workers e IndexedDB no funcionan desde file://). Abrir usa el selector de archivos de
 * Android y guardar, el de "Guardar como" (a través de window.KaintAndroid.saveFile).
 */
public class MainActivity extends Activity {
    private static final String HOST = "appassets.androidplatform.net";
    private static final String START = "https://" + HOST + "/www/index.html";
    private static final int PICK_FILES = 1;
    private static final int SAVE_FILE = 2;
    private static final int PICK_FOLDER = 3;

    private static final Map<String, String> TYPES = new HashMap<>();

    static {
        TYPES.put("html", "text/html");
        TYPES.put("js", "text/javascript");
        TYPES.put("mjs", "text/javascript");
        TYPES.put("css", "text/css");
        TYPES.put("json", "application/json");
        TYPES.put("png", "image/png");
        TYPES.put("jpg", "image/jpeg");
        TYPES.put("svg", "image/svg+xml");
        TYPES.put("ico", "image/x-icon");
        TYPES.put("wasm", "application/wasm");
        TYPES.put("woff", "font/woff");
        TYPES.put("woff2", "font/woff2");
        TYPES.put("ttf", "font/ttf");
        TYPES.put("otf", "font/otf");
        TYPES.put("xaml", "application/xml");
        TYPES.put("xml", "application/xml");
        TYPES.put("txt", "text/plain");
        TYPES.put("md", "text/plain");
    }

    private WebView web;
    private ValueCallback<Uri[]> pendingPick;
    private byte[] pendingSave;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        web = new WebView(this);
        root.addView(web, new FrameLayout.LayoutParams(FrameLayout.LayoutParams.MATCH_PARENT,
                FrameLayout.LayoutParams.MATCH_PARENT));
        setContentView(root);
        // Android 15 dibuja la aplicación de borde a borde: la web queda dentro de las barras del
        // sistema, del recorte de la cámara y del teclado.
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()
                        | WindowInsets.Type.ime());
                view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            } else {
                legacyPadding(view, insets);
            }
            return insets;
        });

        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(true);
        s.setMediaPlaybackRequiresUserGesture(true);
        s.setSupportZoom(false);
        s.setBuiltInZoomControls(false);
        s.setDisplayZoomControls(false);
        s.setLoadWithOverviewMode(true);
        s.setUseWideViewPort(true);
        s.setTextZoom(100);

        // Rendimiento: la WebView ya dibuja con la GPU. Antes iba además en una capa propia
        // (LAYER_TYPE_HARDWARE) y prerrasterizaba lo que no se ve (setOffscreenPreRaster): cada
        // fotograma se copiaba entero otra vez a esa capa, con mucho más trabajo y memoria de la GPU,
        // y con poca memoria la capa dejaba de actualizarse (el lienzo se quedaba congelado aunque el
        // zum y la posición seguían cambiando). Solo se mantiene la prioridad alta mientras se ve.
        web.setLayerType(View.LAYER_TYPE_NONE, null);
        if (Build.VERSION.SDK_INT >= 26)
            web.setRendererPriorityPolicy(WebView.RENDERER_PRIORITY_IMPORTANT, true);

        web.addJavascriptInterface(new Bridge(), "KaintAndroid");
        web.setWebViewClient(new WebViewClient() {
            @Override
            public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                Uri url = request.getUrl();
                if (!HOST.equals(url.getHost()))
                    return null;
                return asset(url.getPath());
            }

            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                // Los enlaces de fuera (web de Kaint, ayuda...) se abren en el navegador.
                Uri url = request.getUrl();
                if (HOST.equals(url.getHost()))
                    return false;
                try {
                    startActivity(new Intent(Intent.ACTION_VIEW, url));
                } catch (ActivityNotFoundException e) {
                    Toast.makeText(MainActivity.this, url.toString(), Toast.LENGTH_SHORT).show();
                }
                return true;
            }
        });
        web.setWebChromeClient(new WebChromeClient() {
            @Override
            public boolean onShowFileChooser(WebView view, ValueCallback<Uri[]> callback, FileChooserParams params) {
                if (pendingPick != null)
                    pendingPick.onReceiveValue(null);
                pendingPick = callback;
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, params.getMode() == FileChooserParams.MODE_OPEN_MULTIPLE);
                try {
                    startActivityForResult(intent, PICK_FILES);
                } catch (ActivityNotFoundException e) {
                    pendingPick = null;
                    return false;
                }
                return true;
            }
        });
        // Atrás (Android 13 y después; desde Android 16 ya no llega a onBackPressed).
        if (Build.VERSION.SDK_INT >= 33)
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::back);
        if (state != null)
            web.restoreState(state);
        else
            web.loadUrl(START);
    }

    // Android 10 y anteriores: los márgenes de las barras del sistema con la API antigua.
    @SuppressWarnings("deprecation")
    private static void legacyPadding(android.view.View view, WindowInsets insets) {
        view.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
    }

    // Un archivo de assets/www con su tipo (los módulos de JavaScript lo necesitan).
    private WebResourceResponse asset(String path) {
        if (path == null || path.contains(".."))
            return notFound();
        String name = path.startsWith("/") ? path.substring(1) : path;
        if (name.isEmpty() || name.equals("www") || name.equals("www/"))
            name = "www/index.html";
        String ext = name.substring(name.lastIndexOf('.') + 1).toLowerCase(Locale.ROOT);
        String type = TYPES.get(ext);
        if (type == null)
            type = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext);
        if (type == null)
            type = "application/octet-stream";
        try {
            InputStream in = getAssets().open(name);
            boolean text = type.startsWith("text/") || type.equals("application/json") || type.endsWith("+xml")
                    || type.equals("application/xml");
            WebResourceResponse r = new WebResourceResponse(type, text ? "utf-8" : null, in);
            Map<String, String> headers = new HashMap<>();
            headers.put("Cache-Control", "no-cache");
            headers.put("Access-Control-Allow-Origin", "https://" + HOST);
            r.setResponseHeaders(headers);
            return r;
        } catch (IOException e) {
            return notFound();
        }
    }

    private static WebResourceResponse notFound() {
        WebResourceResponse r = new WebResourceResponse("text/plain", "utf-8", null);
        r.setStatusCodeAndReasonPhrase(404, "Not Found");
        return r;
    }

    // Lo que la web llama como window.KaintAndroid.
    private class Bridge {
        // Guardar: los bytes del archivo (en base64) y Android pregunta dónde.
        @JavascriptInterface
        public void saveFile(String name, String mime, String base64) {
            final byte[] data;
            try {
                data = Base64.decode(base64, Base64.DEFAULT);
            } catch (IllegalArgumentException e) {
                return;
            }
            runOnUiThread(() -> {
                pendingSave = data;
                Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType(mime == null || mime.isEmpty() ? "application/octet-stream" : mime);
                intent.putExtra(Intent.EXTRA_TITLE, name);
                try {
                    startActivityForResult(intent, SAVE_FILE);
                } catch (ActivityNotFoundException e) {
                    pendingSave = null;
                    Toast.makeText(MainActivity.this, "No se puede guardar: no hay un selector de archivos.",
                            Toast.LENGTH_LONG).show();
                }
            });
        }

        @JavascriptInterface
        public String platform() {
            return "android";
        }

        // --- El «Guardar como» de Kaint (1.3.2, js/ui/FileSaveDialog.js) -------------------------
        // Las carpetas se eligen con el selector de Android (ACTION_OPEN_DOCUMENT_TREE) y el acceso
        // se conserva (takePersistableUriPermission); dentro, se lista, se crean carpetas y se
        // escriben archivos con DocumentsContract. Los identificadores son los de los documentos.

        // Elegir una carpeta, empezando por 'hint' (Pictures, DCIM, Documents...): la respuesta llega
        // a window.kaintFolderPicked(uri, nombre), o (null) si se cancela.
        @JavascriptInterface
        public void pickFolder(String hint) {
            runOnUiThread(() -> {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
                        | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                if (Build.VERSION.SDK_INT >= 26 && hint != null && !hint.isEmpty())
                    intent.putExtra(DocumentsContract.EXTRA_INITIAL_URI,
                            DocumentsContract.buildDocumentUri(EXTERNAL_STORAGE, "primary:" + hint));
                try {
                    startActivityForResult(intent, PICK_FOLDER);
                } catch (ActivityNotFoundException e) {
                    folderPicked(null, null);
                }
            });
        }

        // Las carpetas con acceso: [{uri, name}].
        @JavascriptInterface
        public String folders() {
            JSONArray out = new JSONArray();
            for (UriPermission p : getContentResolver().getPersistedUriPermissions()) {
                Uri uri = p.getUri();
                if (!p.isWritePermission() || !DocumentsContract.isTreeUri(uri))
                    continue;
                try {
                    out.put(new JSONObject().put("uri", uri.toString()).put("name", treeName(uri)));
                } catch (JSONException e) {
                    // (No pasa con cadenas.)
                }
            }
            return out.toString();
        }

        @JavascriptInterface
        public void forgetFolder(String tree) {
            try {
                getContentResolver().releasePersistableUriPermission(Uri.parse(tree),
                        Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            } catch (SecurityException e) {
                // Ya no tenía acceso.
            }
        }

        // Lo que hay en una carpeta ('id' vacío: la carpeta elegida): [{id, name, dir, size, modified}].
        @JavascriptInterface
        public String listFolder(String tree, String id) {
            JSONArray out = new JSONArray();
            try {
                Uri treeUri = Uri.parse(tree);
                String parent = id == null || id.isEmpty() ? DocumentsContract.getTreeDocumentId(treeUri) : id;
                Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parent);
                String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                                    DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE,
                                    DocumentsContract.Document.COLUMN_LAST_MODIFIED};
                try (Cursor c = getContentResolver().query(children, columns, null, null, null)) {
                    while (c != null && c.moveToNext() && out.length() < 3000) {
                        boolean dir = DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2));
                        JSONObject e = new JSONObject().put("id", c.getString(0)).put("name", c.getString(1)).put("dir", dir);
                        if (!dir && !c.isNull(3))
                            e.put("size", c.getLong(3));
                        if (!c.isNull(4))
                            e.put("modified", c.getLong(4));
                        out.put(e);
                    }
                }
            } catch (RuntimeException | JSONException e) {
                // Sin acceso (se quitó desde los ajustes de Android) o carpeta borrada: vacía.
            }
            return out.toString();
        }

        // Crea una carpeta dentro de 'id' y devuelve su identificador ("" si no se pudo).
        @JavascriptInterface
        public String makeFolder(String tree, String id, String name) {
            try {
                Uri created = DocumentsContract.createDocument(getContentResolver(), documentUri(tree, id),
                        DocumentsContract.Document.MIME_TYPE_DIR, name);
                return created == null ? "" : DocumentsContract.getDocumentId(created);
            } catch (Exception e) {
                return "";
            }
        }

        // Escribe un archivo en la carpeta 'id' ('existing': el documento que se reemplaza) y devuelve
        // su identificador ("" si no se pudo).
        @JavascriptInterface
        public String writeFile(String tree, String id, String name, String mime, String base64, String existing) {
            try {
                byte[] data = Base64.decode(base64, Base64.DEFAULT);
                Uri target;
                if (existing != null && !existing.isEmpty()) {
                    target = DocumentsContract.buildDocumentUriUsingTree(Uri.parse(tree), existing);
                } else {
                    target = DocumentsContract.createDocument(getContentResolver(), documentUri(tree, id),
                            mime == null || mime.isEmpty() ? "application/octet-stream" : mime, name);
                }
                if (target == null)
                    return "";
                try (OutputStream out = getContentResolver().openOutputStream(target, "wt")) {
                    if (out == null)
                        return "";
                    out.write(data);
                }
                return DocumentsContract.getDocumentId(target);
            } catch (Exception e) {
                return "";
            }
        }

        // «Descargas»: directamente en la carpeta Descargas del teléfono (Android 10 y después, sin
        // permisos, con MediaStore); antes, con el selector de «Guardar como».
        @JavascriptInterface
        public boolean saveToDownloads(String name, String mime, String base64) {
            if (Build.VERSION.SDK_INT < 29) {
                saveFile(name, mime, base64);
                return true;
            }
            try {
                byte[] data = Base64.decode(base64, Base64.DEFAULT);
                ContentResolver resolver = getContentResolver();
                ContentValues values = new ContentValues();
                values.put(MediaStore.MediaColumns.DISPLAY_NAME, name);
                values.put(MediaStore.MediaColumns.MIME_TYPE, mime == null || mime.isEmpty() ? "application/octet-stream" : mime);
                values.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
                values.put(MediaStore.MediaColumns.IS_PENDING, 1);
                Uri uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
                if (uri == null)
                    return false;
                try (OutputStream out = resolver.openOutputStream(uri, "w")) {
                    if (out == null)
                        return false;
                    out.write(data);
                }
                values.clear();
                values.put(MediaStore.MediaColumns.IS_PENDING, 0);
                resolver.update(uri, values, null, null);
                runOnUiThread(() -> Toast.makeText(MainActivity.this, name, Toast.LENGTH_SHORT).show());
                return true;
            } catch (Exception e) {
                return false;
            }
        }
    }

    private static final String EXTERNAL_STORAGE = "com.android.externalstorage.documents";

    // El documento 'id' de una carpeta con acceso ('id' vacío: la carpeta elegida).
    private static Uri documentUri(String tree, String id) {
        Uri treeUri = Uri.parse(tree);
        return DocumentsContract.buildDocumentUriUsingTree(treeUri,
                id == null || id.isEmpty() ? DocumentsContract.getTreeDocumentId(treeUri) : id);
    }

    // El nombre de una carpeta con acceso (el de su documento; si no se puede leer, el del final de la ruta).
    private String treeName(Uri tree) {
        String id = DocumentsContract.getTreeDocumentId(tree);
        try (Cursor c = getContentResolver().query(DocumentsContract.buildDocumentUriUsingTree(tree, id),
                new String[] {DocumentsContract.Document.COLUMN_DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0))
                return c.getString(0);
        } catch (RuntimeException e) {
            // Sin acceso.
        }
        int colon = id.lastIndexOf(':');
        String tail = colon >= 0 ? id.substring(colon + 1) : id;
        return tail.isEmpty() ? id : tail.substring(tail.lastIndexOf('/') + 1);
    }

    private void folderPicked(String uri, String name) {
        web.evaluateJavascript("window.kaintFolderPicked && window.kaintFolderPicked(" + (uri == null ? "null" : JSONObject.quote(uri))
                + ", " + (name == null ? "null" : JSONObject.quote(name)) + ")", null);
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == PICK_FILES && pendingPick != null) {
            Uri[] uris = null;
            if (result == RESULT_OK && data != null) {
                if (data.getClipData() != null) {
                    uris = new Uri[data.getClipData().getItemCount()];
                    for (int i = 0; i < uris.length; ++i)
                        uris[i] = data.getClipData().getItemAt(i).getUri();
                } else if (data.getData() != null) {
                    uris = new Uri[] {data.getData()};
                }
            }
            pendingPick.onReceiveValue(uris);
            pendingPick = null;
        } else if (request == PICK_FOLDER) {
            Uri tree = result == RESULT_OK && data != null ? data.getData() : null;
            if (tree == null) {
                folderPicked(null, null);
                return;
            }
            try {
                getContentResolver().takePersistableUriPermission(tree,
                        Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            } catch (SecurityException e) {
                // (Sin acceso duradero: sirve para esta vez.)
            }
            folderPicked(tree.toString(), treeName(tree));
        } else if (request == SAVE_FILE) {
            byte[] bytes = pendingSave;
            pendingSave = null;
            if (result != RESULT_OK || data == null || data.getData() == null || bytes == null)
                return;
            try (OutputStream out = getContentResolver().openOutputStream(data.getData(), "wt")) {
                if (out == null)
                    throw new IOException("sin destino");
                out.write(bytes);
                Toast.makeText(this, "Guardado", Toast.LENGTH_SHORT).show();
            } catch (IOException e) {
                Toast.makeText(this, "No se pudo guardar: " + e.getMessage(), Toast.LENGTH_LONG).show();
            }
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
        // Copia de recuperación de las imágenes sin guardar por si Android cierra la aplicación.
        web.evaluateJavascript("window.kaint && window.kaint.autosave && window.kaint.autosave()", null);
    }

    @Override
    protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        web.saveState(state);
    }

    @Override
    @SuppressWarnings("deprecation")
    public void onBackPressed() {
        back();
    }

    // Atrás: cierra el diálogo abierto (Configuración ocupa toda la pantalla); si no hay ninguno, sale,
    // y con imágenes sin guardar pregunta antes.
    private void back() {
        web.evaluateJavascript("window.kaint && window.kaint.back && window.kaint.back() ? 'closed'"
                        + " : !!(window.kaint && window.kaint.docs && window.kaint.docs.some(function (d) { return d.isModified(); }))",
                value -> {
                    if ("\"closed\"".equals(value))
                        return;
                    if (!"true".equals(value)) {
                        finish();
                        return;
                    }
                    boolean spanish = Locale.getDefault().getLanguage().equals("es");
                    new AlertDialog.Builder(this)
                            .setTitle("Kaint")
                            .setMessage(spanish ? "Hay imágenes sin guardar. ¿Salir de todos modos?"
                                                : "There are unsaved images. Quit anyway?")
                            .setPositiveButton(spanish ? "Salir" : "Quit", (d, w) -> finish())
                            .setNegativeButton(spanish ? "Cancelar" : "Cancel", null)
                            .show();
                });
    }

    @Override
    protected void onDestroy() {
        if (web != null) {
            web.removeJavascriptInterface("KaintAndroid");
            web.destroy();
        }
        super.onDestroy();
    }
}
