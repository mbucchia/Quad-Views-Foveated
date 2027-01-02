// MIT License
//
// Copyright(c) 2026 Matthieu Bucchianeri
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this softwareand associated documentation files(the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and /or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions :
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

using System.Collections.Generic;
using System.Globalization;

namespace QuadViewsUI
{
    // The translations of the English text, for the display language of Windows.
    static class Translations
    {
        static readonly Dictionary<string, string> French = new Dictionary<string, string>
        {
            { "No application running", "Aucune application en cours" },
            { "Start an OpenXR application to edit its settings.", "Lancez une application OpenXR pour modifier ses réglages." },
            { "The application is starting.", "L'application démarre." },
            { "The application is using quad views.", "L'application utilise les Quad Views." },
            { "The application is using stereo instead of quad views.", "L'application utilise la stéréo au lieu des Quad Views." },
            { "The application has not requested quad views.", "L'application n'a pas demandé les Quad Views." },
            { "The application is no longer running.", "L'application n'est plus en cours d'exécution." },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} ms GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} ms CPU" },
            { "Record to CSV...", "Enregistrer en CSV..." },
            { "Stop", "Arrêter" },
            { "Failed to write the CSV file: {0}", "Échec de l'écriture du fichier CSV : {0}" },
            { "Disable quad views (requires restart)", "Désactiver les Quad Views (relancer l'application)" },
            { "Resolution (requires restart)", "Résolution (relancer l'application)" },
            { "Resolution", "Résolution" },
            { "Peripheral resolution", "Résolution périphérique" },
            { "Focus resolution", "Résolution du focus" },
            { "Eye tracking is in use.", "Le suivi oculaire est utilisé." },
            { "Eye tracking is not in use.", "Le suivi oculaire n'est pas utilisé." },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "Le suivi oculaire est pris en charge mais ne donne aucune donnée. Essayez de porter le casque." },
            { "Focus region width", "Largeur de la zone de focus" },
            { "Focus region height", "Hauteur de la zone de focus" },
            { "Focus region width (Fixed)", "Largeur de la zone de focus (fixe)" },
            { "Focus region height (Fixed)", "Hauteur de la zone de focus (fixe)" },
            { "{0:0.0}% fewer pixels than stereo.", "{0:0.0} % de pixels en moins par rapport à la stéréo." },
            { "{0:0.0}% more pixels than stereo.", "{0:0.0} % de pixels en plus par rapport à la stéréo." },
            { "Image and performance", "Image et performances" },
            { "Sharpening (FidelityFX CAS)", "Netteté (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Mode Turbo (EXPÉRIMENTAL, peut causer des problèmes)" },
            { "Show focus region", "Afficher la zone de focus" },
            { "Focus region vertical offset", "Décalage vertical de la zone de focus" },
            { "Reset Defaults", "Réinitialiser" },
            { "Show Log", "Afficher le log" },
            { "Hide Log", "Masquer le log" },
            { "Failed to read the settings: {0}", "Échec de la lecture des réglages : {0}" },
            { "Failed to save the settings: {0}", "Échec de l'enregistrement des réglages : {0}" },
            { "Close without saving?", "Fermer sans enregistrer ?" },
            { "No log file yet. It is created when an OpenXR application runs.", "Pas encore de fichier log. Il est créé au lancement d'une application OpenXR." },
            { "Failed to read the log file: {0}", "Échec de la lecture du fichier log : {0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "La couche API OpenXR est désactivée. Les applications ne peuvent pas utiliser les Quad Views." },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "La couche API OpenXR n'est pas enregistrée. Les applications ne peuvent pas utiliser les Quad Views." },
            { "Enable it now?", "L'activer maintenant ?" },
            { "The OpenXR API layer was not enabled.", "La couche API OpenXR n'a pas été activée." },
            { "The OpenXR API layer was not disabled.", "La couche API OpenXR n'a pas été désactivée." },
            { "No application will use the OpenXR API layer until you enable it again.", "Aucune application n'utilisera la couche API OpenXR tant que vous ne l'aurez pas réactivée." },
            { "Disable it now?", "La désactiver maintenant ?" },
            { "Disable Layer", "Désactiver la couche" },
            { "Enable Layer", "Activer la couche" },
            { "Update to {0}", "Mise à jour {0}" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "Activer le moteur de rendu Unity personnalisé (améliore la compatibilité)" },
        };

        static readonly Dictionary<string, string> German = new Dictionary<string, string>
        {
            { "No application running", "Keine Anwendung aktiv" },
            { "Start an OpenXR application to edit its settings.", "Starten Sie eine OpenXR-Anwendung, um ihre Einstellungen zu bearbeiten." },
            { "The application is starting.", "Die Anwendung wird gestartet." },
            { "The application is using quad views.", "Die Anwendung verwendet Quad Views." },
            { "The application is using stereo instead of quad views.", "Die Anwendung verwendet Stereo statt Quad Views." },
            { "The application has not requested quad views.", "Die Anwendung hat keine Quad Views angefordert." },
            { "The application is no longer running.", "Die Anwendung läuft nicht mehr." },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} ms GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} ms CPU" },
            { "Record to CSV...", "CSV aufzeichnen..." },
            { "Stop", "Stoppen" },
            { "Failed to write the CSV file: {0}", "Fehler beim Schreiben der CSV-Datei: {0}" },
            { "Disable quad views (requires restart)", "Quad Views deaktivieren (Neustart der Anwendung nötig)" },
            { "Resolution (requires restart)", "Auflösung (Neustart der Anwendung nötig)" },
            { "Resolution", "Auflösung" },
            { "Peripheral resolution", "Periphere Auflösung" },
            { "Focus resolution", "Fokusauflösung" },
            { "Eye tracking is in use.", "Eye-Tracking wird verwendet." },
            { "Eye tracking is not in use.", "Eye-Tracking wird nicht verwendet." },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "Eye-Tracking wird unterstützt, liefert aber keine Daten. Setzen Sie das Headset auf." },
            { "Focus region width", "Breite des Fokusbereichs" },
            { "Focus region height", "Höhe des Fokusbereichs" },
            { "Focus region width (Fixed)", "Breite des Fokusbereichs (fest)" },
            { "Focus region height (Fixed)", "Höhe des Fokusbereichs (fest)" },
            { "{0:0.0}% fewer pixels than stereo.", "{0:0.0} % weniger Pixel als Stereo." },
            { "{0:0.0}% more pixels than stereo.", "{0:0.0} % mehr Pixel als Stereo." },
            { "Image and performance", "Bild und Leistung" },
            { "Sharpening (FidelityFX CAS)", "Schärfung (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Turbo-Modus (EXPERIMENTELL, kann Probleme verursachen)" },
            { "Show focus region", "Fokusbereich anzeigen" },
            { "Focus region vertical offset", "Vertikaler Versatz des Fokusbereichs" },
            { "Reset Defaults", "Zurücksetzen" },
            { "Show Log", "Log anzeigen" },
            { "Hide Log", "Log schließen" },
            { "Failed to read the settings: {0}", "Fehler beim Lesen der Einstellungen: {0}" },
            { "Failed to save the settings: {0}", "Fehler beim Speichern der Einstellungen: {0}" },
            { "Close without saving?", "Ohne Speichern schließen?" },
            { "No log file yet. It is created when an OpenXR application runs.", "Noch keine Logdatei. Sie wird erstellt, wenn eine OpenXR-Anwendung läuft." },
            { "Failed to read the log file: {0}", "Fehler beim Lesen der Logdatei: {0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "Der OpenXR-API-Layer ist deaktiviert. Anwendungen können Quad Views nicht verwenden." },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "Der OpenXR-API-Layer ist nicht registriert. Anwendungen können Quad Views nicht verwenden." },
            { "Enable it now?", "Jetzt aktivieren?" },
            { "The OpenXR API layer was not enabled.", "Der OpenXR-API-Layer wurde nicht aktiviert." },
            { "The OpenXR API layer was not disabled.", "Der OpenXR-API-Layer wurde nicht deaktiviert." },
            { "No application will use the OpenXR API layer until you enable it again.", "Keine Anwendung verwendet den OpenXR-API-Layer, bis Sie ihn wieder aktivieren." },
            { "Disable it now?", "Jetzt deaktivieren?" },
            { "Disable Layer", "Layer deaktivieren" },
            { "Enable Layer", "Layer aktivieren" },
            { "Update to {0}", "Update auf {0}" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "Eigenen Unity-Renderer verwenden (verbessert die Kompatibilität)" },
        };

        static readonly Dictionary<string, string> Spanish = new Dictionary<string, string>
        {
            { "No application running", "Ninguna aplicación en ejecución" },
            { "Start an OpenXR application to edit its settings.", "Inicie una aplicación OpenXR para editar sus ajustes." },
            { "The application is starting.", "La aplicación se está iniciando." },
            { "The application is using quad views.", "La aplicación usa Quad Views." },
            { "The application is using stereo instead of quad views.", "La aplicación usa estéreo en lugar de Quad Views." },
            { "The application has not requested quad views.", "La aplicación no ha solicitado Quad Views." },
            { "The application is no longer running.", "La aplicación ya no se está ejecutando." },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} ms GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} ms CPU" },
            { "Record to CSV...", "Grabar en CSV..." },
            { "Stop", "Detener" },
            { "Failed to write the CSV file: {0}", "Error al escribir el archivo CSV: {0}" },
            { "Disable quad views (requires restart)", "Desactivar Quad Views (requiere reiniciar la aplicación)" },
            { "Resolution (requires restart)", "Resolución (requiere reiniciar la aplicación)" },
            { "Resolution", "Resolución" },
            { "Peripheral resolution", "Resolución periférica" },
            { "Focus resolution", "Resolución de enfoque" },
            { "Eye tracking is in use.", "El seguimiento ocular está en uso." },
            { "Eye tracking is not in use.", "El seguimiento ocular no está en uso." },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "El seguimiento ocular es compatible, pero no da datos. Pruebe a ponerse el visor." },
            { "Focus region width", "Ancho de la zona de enfoque" },
            { "Focus region height", "Alto de la zona de enfoque" },
            { "Focus region width (Fixed)", "Ancho de la zona de enfoque (fija)" },
            { "Focus region height (Fixed)", "Alto de la zona de enfoque (fija)" },
            { "{0:0.0}% fewer pixels than stereo.", "{0:0.0} % menos píxeles que en estéreo." },
            { "{0:0.0}% more pixels than stereo.", "{0:0.0} % más píxeles que en estéreo." },
            { "Image and performance", "Imagen y rendimiento" },
            { "Sharpening (FidelityFX CAS)", "Nitidez (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Modo Turbo (EXPERIMENTAL, puede causar problemas)" },
            { "Show focus region", "Mostrar la zona de enfoque" },
            { "Focus region vertical offset", "Desplazamiento vertical de la zona de enfoque" },
            { "Reset Defaults", "Restablecer" },
            { "Show Log", "Mostrar log" },
            { "Hide Log", "Ocultar log" },
            { "Failed to read the settings: {0}", "Error al leer los ajustes: {0}" },
            { "Failed to save the settings: {0}", "Error al guardar los ajustes: {0}" },
            { "Close without saving?", "¿Cerrar sin guardar?" },
            { "No log file yet. It is created when an OpenXR application runs.", "Aún no hay archivo de log. Se crea al ejecutar una aplicación OpenXR." },
            { "Failed to read the log file: {0}", "Error al leer el archivo de log: {0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "La capa de API de OpenXR está desactivada. Las aplicaciones no pueden usar Quad Views." },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "La capa de API de OpenXR no está registrada. Las aplicaciones no pueden usar Quad Views." },
            { "Enable it now?", "¿Activarla ahora?" },
            { "The OpenXR API layer was not enabled.", "La capa de API de OpenXR no se ha activado." },
            { "The OpenXR API layer was not disabled.", "La capa de API de OpenXR no se ha desactivado." },
            { "No application will use the OpenXR API layer until you enable it again.", "Ninguna aplicación usará la capa de API de OpenXR hasta que vuelva a activarla." },
            { "Disable it now?", "¿Desactivarla ahora?" },
            { "Disable Layer", "Desactivar capa" },
            { "Enable Layer", "Activar capa" },
            { "Update to {0}", "Actualizar a {0}" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "Usar el renderizador personalizado de Unity (mejora la compatibilidad)" },
        };

        static readonly Dictionary<string, string> SimplifiedChinese = new Dictionary<string, string>
        {
            { "No application running", "没有正在运行的应用" },
            { "Start an OpenXR application to edit its settings.", "启动 OpenXR 应用后即可编辑其设置。" },
            { "The application is starting.", "应用正在启动。" },
            { "The application is using quad views.", "应用正在使用 Quad Views。" },
            { "The application is using stereo instead of quad views.", "应用正在使用立体渲染，而不是 Quad Views。" },
            { "The application has not requested quad views.", "应用未请求 Quad Views。" },
            { "The application is no longer running.", "应用已退出。" },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} ms GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} ms CPU" },
            { "Record to CSV...", "记录到 CSV..." },
            { "Stop", "停止" },
            { "Failed to write the CSV file: {0}", "写入 CSV 文件失败：{0}" },
            { "Disable quad views (requires restart)", "禁用 Quad Views（需重启应用）" },
            { "Resolution (requires restart)", "分辨率（需重启应用）" },
            { "Resolution", "分辨率" },
            { "Peripheral resolution", "周边分辨率" },
            { "Focus resolution", "焦点分辨率" },
            { "Eye tracking is in use.", "正在使用眼动追踪。" },
            { "Eye tracking is not in use.", "未使用眼动追踪。" },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "支持眼动追踪，但没有数据。请尝试戴上头显。" },
            { "Focus region width", "焦点区域宽度" },
            { "Focus region height", "焦点区域高度" },
            { "Focus region width (Fixed)", "焦点区域宽度（固定）" },
            { "Focus region height (Fixed)", "焦点区域高度（固定）" },
            { "{0:0.0}% fewer pixels than stereo.", "像素比立体渲染少 {0:0.0}%。" },
            { "{0:0.0}% more pixels than stereo.", "像素比立体渲染多 {0:0.0}%。" },
            { "Image and performance", "画质与性能" },
            { "Sharpening (FidelityFX CAS)", "锐化 (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Turbo 模式（实验性，可能导致问题）" },
            { "Show focus region", "显示焦点区域" },
            { "Focus region vertical offset", "焦点区域垂直偏移" },
            { "Reset Defaults", "恢复默认值" },
            { "Show Log", "显示日志" },
            { "Hide Log", "隐藏日志" },
            { "Failed to read the settings: {0}", "读取设置失败：{0}" },
            { "Failed to save the settings: {0}", "保存设置失败：{0}" },
            { "Close without saving?", "不保存并关闭？" },
            { "No log file yet. It is created when an OpenXR application runs.", "暂无日志文件。运行 OpenXR 应用时会自动创建。" },
            { "Failed to read the log file: {0}", "读取日志文件失败：{0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "OpenXR API 层已禁用。应用无法使用 Quad Views。" },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "OpenXR API 层未注册。应用无法使用 Quad Views。" },
            { "Enable it now?", "现在启用吗？" },
            { "The OpenXR API layer was not enabled.", "OpenXR API 层未能启用。" },
            { "The OpenXR API layer was not disabled.", "OpenXR API 层未能禁用。" },
            { "No application will use the OpenXR API layer until you enable it again.", "在您重新启用之前，任何应用都不会使用 OpenXR API 层。" },
            { "Disable it now?", "现在禁用吗？" },
            { "Disable Layer", "禁用 API 层" },
            { "Enable Layer", "启用 API 层" },
            { "Update to {0}", "更新到 {0}" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "启用自定义 Unity 渲染器（提高兼容性）" },
        };

        static readonly Dictionary<string, string> Japanese = new Dictionary<string, string>
        {
            { "No application running", "実行中のアプリはありません" },
            { "Start an OpenXR application to edit its settings.", "OpenXR アプリを起動すると設定を編集できます。" },
            { "The application is starting.", "アプリを起動しています。" },
            { "The application is using quad views.", "アプリは Quad Views を使用しています。" },
            { "The application is using stereo instead of quad views.", "アプリは Quad Views ではなくステレオを使用しています。" },
            { "The application has not requested quad views.", "アプリは Quad Views を要求していません。" },
            { "The application is no longer running.", "アプリは終了しました。" },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} ms GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} ms CPU" },
            { "Record to CSV...", "CSV に記録..." },
            { "Stop", "停止" },
            { "Failed to write the CSV file: {0}", "CSV ファイルに書き込めませんでした: {0}" },
            { "Disable quad views (requires restart)", "Quad Views を無効にする（アプリの再起動が必要）" },
            { "Resolution (requires restart)", "解像度（アプリの再起動が必要）" },
            { "Resolution", "解像度" },
            { "Peripheral resolution", "周辺部の解像度" },
            { "Focus resolution", "フォーカス部の解像度" },
            { "Eye tracking is in use.", "アイトラッキングを使用しています。" },
            { "Eye tracking is not in use.", "アイトラッキングを使用していません。" },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "アイトラッキングに対応していますが、データがありません。ヘッドセットを装着してください。" },
            { "Focus region width", "フォーカス領域の幅" },
            { "Focus region height", "フォーカス領域の高さ" },
            { "Focus region width (Fixed)", "フォーカス領域の幅（固定）" },
            { "Focus region height (Fixed)", "フォーカス領域の高さ（固定）" },
            { "{0:0.0}% fewer pixels than stereo.", "ピクセル数はステレオより {0:0.0}% 少なくなります。" },
            { "{0:0.0}% more pixels than stereo.", "ピクセル数はステレオより {0:0.0}% 多くなります。" },
            { "Image and performance", "画質とパフォーマンス" },
            { "Sharpening (FidelityFX CAS)", "シャープ化 (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Turbo モード（実験的、問題が発生する可能性があります）" },
            { "Show focus region", "フォーカス領域を表示" },
            { "Focus region vertical offset", "フォーカス領域の垂直オフセット" },
            { "Reset Defaults", "既定値に戻す" },
            { "Show Log", "ログを表示" },
            { "Hide Log", "ログを非表示" },
            { "Failed to read the settings: {0}", "設定を読み込めませんでした: {0}" },
            { "Failed to save the settings: {0}", "設定を保存できませんでした: {0}" },
            { "Close without saving?", "保存せずに閉じますか？" },
            { "No log file yet. It is created when an OpenXR application runs.", "ログファイルはまだありません。OpenXR アプリを実行すると作成されます。" },
            { "Failed to read the log file: {0}", "ログファイルを読み込めませんでした: {0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "OpenXR API レイヤーが無効になっています。アプリで Quad Views を使用できません。" },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "OpenXR API レイヤーが登録されていません。アプリで Quad Views を使用できません。" },
            { "Enable it now?", "今すぐ有効にしますか？" },
            { "The OpenXR API layer was not enabled.", "OpenXR API レイヤーは有効になりませんでした。" },
            { "The OpenXR API layer was not disabled.", "OpenXR API レイヤーは無効になりませんでした。" },
            { "No application will use the OpenXR API layer until you enable it again.", "再び有効にするまで、どのアプリも OpenXR API レイヤーを使用しません。" },
            { "Disable it now?", "今すぐ無効にしますか？" },
            { "Disable Layer", "レイヤーを無効化" },
            { "Enable Layer", "レイヤーを有効化" },
            { "Update to {0}", "{0} に更新" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "カスタム Unity レンダラーを使用する（互換性が向上）" },
        };

        static readonly Dictionary<string, string> Russian = new Dictionary<string, string>
        {
            { "No application running", "Нет запущенных приложений" },
            { "Start an OpenXR application to edit its settings.", "Запустите приложение OpenXR, чтобы изменить его настройки." },
            { "The application is starting.", "Приложение запускается." },
            { "The application is using quad views.", "Приложение использует Quad Views." },
            { "The application is using stereo instead of quad views.", "Приложение использует стерео вместо Quad Views." },
            { "The application has not requested quad views.", "Приложение не запросило Quad Views." },
            { "The application is no longer running.", "Приложение больше не запущено." },
            { "{0:0.0} FPS", "{0:0.0} FPS" },
            { "{0:0.0} ms GPU", "{0:0.0} мс GPU" },
            { "{0:0.0} ms CPU", "{0:0.0} мс CPU" },
            { "Record to CSV...", "Запись в CSV..." },
            { "Stop", "Остановить" },
            { "Failed to write the CSV file: {0}", "Не удалось записать файл CSV: {0}" },
            { "Disable quad views (requires restart)", "Отключить Quad Views (нужен перезапуск приложения)" },
            { "Resolution (requires restart)", "Разрешение (нужен перезапуск приложения)" },
            { "Resolution", "Разрешение" },
            { "Peripheral resolution", "Разрешение периферии" },
            { "Focus resolution", "Разрешение фокуса" },
            { "Eye tracking is in use.", "Отслеживание взгляда используется." },
            { "Eye tracking is not in use.", "Отслеживание взгляда не используется." },
            { "Eye tracking is supported but has no data. Try wearing the headset.", "Отслеживание взгляда поддерживается, но данных нет. Попробуйте надеть шлем." },
            { "Focus region width", "Ширина зоны фокуса" },
            { "Focus region height", "Высота зоны фокуса" },
            { "Focus region width (Fixed)", "Ширина зоны фокуса (фиксированная)" },
            { "Focus region height (Fixed)", "Высота зоны фокуса (фиксированная)" },
            { "{0:0.0}% fewer pixels than stereo.", "На {0:0.0} % меньше пикселей, чем в стерео." },
            { "{0:0.0}% more pixels than stereo.", "На {0:0.0} % больше пикселей, чем в стерео." },
            { "Image and performance", "Изображение и производительность" },
            { "Sharpening (FidelityFX CAS)", "Резкость (FidelityFX CAS)" },
            { "Turbo mode (EXPERIMENTAL, may cause issues)", "Режим Turbo (ЭКСПЕРИМЕНТАЛЬНЫЙ, возможны проблемы)" },
            { "Show focus region", "Показать зону фокуса" },
            { "Focus region vertical offset", "Вертикальное смещение зоны фокуса" },
            { "Reset Defaults", "Сбросить" },
            { "Show Log", "Показать лог" },
            { "Hide Log", "Скрыть лог" },
            { "Failed to read the settings: {0}", "Не удалось прочитать настройки: {0}" },
            { "Failed to save the settings: {0}", "Не удалось сохранить настройки: {0}" },
            { "Close without saving?", "Закрыть без сохранения?" },
            { "No log file yet. It is created when an OpenXR application runs.", "Файла лога пока нет. Он создаётся при запуске приложения OpenXR." },
            { "Failed to read the log file: {0}", "Не удалось прочитать файл лога: {0}" },
            { "The OpenXR API layer is disabled. Applications cannot use quad views.", "Слой OpenXR API отключён. Приложения не могут использовать Quad Views." },
            { "The OpenXR API layer is not registered. Applications cannot use quad views.", "Слой OpenXR API не зарегистрирован. Приложения не могут использовать Quad Views." },
            { "Enable it now?", "Включить его сейчас?" },
            { "The OpenXR API layer was not enabled.", "Слой OpenXR API не был включён." },
            { "The OpenXR API layer was not disabled.", "Слой OpenXR API не был отключён." },
            { "No application will use the OpenXR API layer until you enable it again.", "Приложения не будут использовать слой OpenXR API, пока вы снова его не включите." },
            { "Disable it now?", "Отключить его сейчас?" },
            { "Disable Layer", "Отключить слой" },
            { "Enable Layer", "Включить слой" },
            { "Update to {0}", "Обновить до {0}" },
            { "Enable use of custom Unity Renderer (increases compatibility)", "Использовать собственный рендерер Unity (повышает совместимость)" },
        };

        static readonly Dictionary<string, Dictionary<string, string>> Languages = new Dictionary<string, Dictionary<string, string>>
        {
            { "fr", French },
            { "de", German },
            { "es", Spanish },
            { "zh-Hans", SimplifiedChinese },
            { "ja", Japanese },
            { "ru", Russian },
        };

        static readonly Dictionary<string, string> Current = GetCurrent();

        static Dictionary<string, string> GetCurrent()
        {
            for (var culture = CultureInfo.CurrentUICulture; culture.Name != ""; culture = culture.Parent)
            {
                if (Languages.TryGetValue(culture.Name, out var language))
                {
                    return language;
                }
            }
            return new Dictionary<string, string>();
        }

        public static string Get(string text)
        {
            return Current.TryGetValue(text, out var translation) ? translation : text;
        }

        public static string Format(string format, params object[] args)
        {
            return string.Format(Get(format), args);
        }
    }
}
