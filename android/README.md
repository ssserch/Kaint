# Kaint.APK

La versión web de Kaint (`../KaintHTML`) como aplicación de Android: una sola actividad con un
WebView que sirve la web desde la propia aplicación (`https://appassets.androidplatform.net/www/`,
un origen seguro, así funcionan los módulos de JavaScript, los Web Workers e IndexedDB). Abrir usa el
selector de archivos de Android y guardar, el de «Guardar como» (`window.KaintAndroid.saveFile`).

Con «Guardar con el diálogo de Kaint» (Configuración, 1.3.2), el «Guardar como» propio de la web
(`js/ui/FileSaveDialog.js`) usa además `pickFolder`, `folders`, `forgetFolder`, `listFolder`,
`makeFolder` y `writeFile` (carpetas elegidas con el selector de Android, con acceso duradero) y
`saveToDownloads` (directamente en Descargas con MediaStore, Android 10 y después).
