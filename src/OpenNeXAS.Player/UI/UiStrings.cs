using System.Globalization;

namespace OpenNeXAS.Player.UI;

/// <summary>
/// UI strings in Vietnamese, English and Japanese (matching OpenShiina's multi-language experience).
/// </summary>
public static class UiStrings
{
    public static string CurrentCode { get; private set; } = "en";

    public static IReadOnlyList<(string Code, string Name)> Languages { get; } =
    [
        ("auto", "System / Tự động"),
        ("vi", "Tiếng Việt"),
        ("en", "English"),
        ("ja", "日本語"),
    ];

    public static void Apply(string? code)
    {
        if (string.IsNullOrWhiteSpace(code) || code == "auto")
        {
            string iso = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName.ToLowerInvariant();
            CurrentCode = iso is "vi" or "ja" ? iso : "en";
        }
        else
        {
            CurrentCode = code is "vi" or "ja" or "en" ? code : "en";
        }
    }

    private static string T(string vi, string en, string ja) => CurrentCode switch
    {
        "vi" => vi,
        "ja" => ja,
        _ => en,
    };

    // Navigation & library
    public static string Library => T("Thư viện", "Library", "ライブラリ");
    public static string AddGame => T("Thêm game…", "Add games…", "ゲームを追加…");
    public static string Settings => T("Cài đặt", "Settings", "設定");
    public static string SearchGames => T("Tìm kiếm game… (Ctrl+F)", "Search games… (Ctrl+F)", "ゲームを検索… (Ctrl+F)");
    public static string OrderRecent => T("Gần đây", "Recent", "最近プレイ");
    public static string OrderByName => T("Tên A–Z", "Name A–Z", "名前順");
    public static string OrderTip => T("Đổi thứ tự sắp xếp", "Change sort order", "並び順を切り替え");
    public static string NoGamesYet => T("Chưa có game nào trong thư viện.", "No games in your library yet.", "ライブラリにゲームがありません。");
    public static string NoGamesMatch => T("Không tìm thấy game nào khớp từ khóa.", "No games match your search.", "検索に一致するゲームがありません。");
    public static string WelcomeText => T(
        "Chọn thư mục chứa game NeXAS (hoặc thư mục cha chứa nhiều game) để thêm vào thư viện. Hỗ trợ đầy đủ các thế hệ Parfait (2005), Aozora (2006), Majikoi (2009) và Majikoi S (2012).",
        "Add a NeXAS game folder — or a parent folder containing multiple games — to begin. Supports Parfait (2005), Aozora (2006), Majikoi (2009), and Majikoi S (2012) generations.",
        "NeXASゲームのフォルダ（または複数ゲームの親フォルダ）を追加してください。パルフェ(2005)・この青空に約束を―(2006)・まじこい(2009)世代に対応しています。");
    public static string Continue => T("Tiếp tục", "Continue", "つづきから");
    public static string Play => T("Chơi", "Play", "プレイ");
    public static string PlayGame => T("Chơi {0}", "Play {0}", "{0} をプレイ");
    public static string More => T("Tùy chọn khác", "More options", "その他");
    public static string OpenSaveFolder => T("Mở thư mục lưu (Save)", "Open save folder", "セーブフォルダを開く");
    public static string OpenGameFolder => T("Mở thư mục game", "Open game folder", "ゲームフォルダを開く");
    public static string UnlockAll => T("Mở khóa tất cả (Unlock All)", "Unlock All", "全開放 (Unlock All)");
    public static string UnlockAllHelp => T(
        "Mở toàn bộ CG, Music, Replay, Event & Extra ở màn hình Title (không sửa save thật).",
        "Unlocks all CG, Music, Replay, Event & Title Extra without modifying your real save.",
        "実際のセーブを変更せずに全CG・BGM・回想・イベント・Extraを開放します。");
    public static string UnlockAllBadge => T("★ Unlock All", "★ Unlock All", "★ 全開放");
    public static string RemoveMenu => T("Xóa khỏi thư viện…", "Remove…", "削除…");
    public static string BackToLibrary => T("← Thư viện", "← Library", "← ライブラリ");
    public static string SelectGameFolder => T("Chọn thư mục game NeXAS (hoặc thư mục chứa nhiều game)", "Select a NeXAS game folder (or folder of games)", "NeXASゲームのフォルダを選択");
    public static string AddedGames => T("Đã thêm {0} game vào thư viện.", "Added {0} game(s) to library.", "{0} 本のゲームを追加しました。");
    public static string NoNexasFound => T("Không tìm thấy gói .pac NeXAS nào trong thư mục đã chọn.", "No NeXAS .pac archives found in the selected folder.", "選択したフォルダにNeXASの .pac が見つかりません。");
    public static string FolderNoLocalPath => T("Thư mục này không có đường dẫn cục bộ.", "This folder has no local file path.", "このフォルダにはローカルパスがありません。");

    // Facts & sizes
    public static string PlayedWhen => T("Chơi gần nhất: {0}", "Last played {0}", "最終プレイ: {0}");
    public static string NotPlayedYet => T("Chưa chơi lần nào", "Not played yet", "未プレイ");
    public static string FolderGone => T("Không tìm thấy thư mục game", "Game folder not found", "フォルダが見つかりません");
    public static string FolderGoneMessage => T("Không tìm thấy thư mục của {0}:\n{1}", "Could not find folder for {0}:\n{1}", "{0} のフォルダが見つかりません:\n{1}");
    public static string PlayTimeUnderMinute => T("Thời gian chơi: dưới 1 phút", "Played under a minute", "プレイ時間: 1分未満");
    public static string PlayTime => T("Thời gian chơi: {0}", "Played {0}", "プレイ時間: {0}");
    public static string Measuring => T("Đang tính dung lượng…", "Measuring size…", "サイズを計算中…");
    public static string SavesSize => T("Save: {0}", "Saves: {0}", "セーブ: {0}");
    public static string NoSavesYet => T("Chưa có save", "No saves yet", "セーブなし");
    public static string SavesOnly => T("Chỉ còn save: {0}", "Saves only: {0}", "セーブのみ: {0}");
    public static string SizeBytes => T("{0} B", "{0} B", "{0} B");
    public static string AgoJustNow => T("vừa xong", "just now", "たった今");
    public static string AgoMinute => T("1 phút trước", "1 minute ago", "1分前");
    public static string AgoMinutes => T("{0} phút trước", "{0} minutes ago", "{0}分前");
    public static string AgoHour => T("1 giờ trước", "1 hour ago", "1時間前");
    public static string AgoHours => T("{0} giờ trước", "{0} hours ago", "{0}時間前");
    public static string AgoYesterday => T("hôm qua", "yesterday", "昨日");
    public static string AgoDays => T("{0} ngày trước", "{0} days ago", "{0}日前");
    public static string AgoDate => T("ngày {0}", "on {0}", "{0}");
    public static string DurationMinutes => T("{0} phút", "{0} min", "{0}分");
    public static string DurationHours => T("{0} giờ", "{0} h", "{0}時間");
    public static string DurationHoursMinutes => T("{0} giờ {1} phút", "{0} h {1} min", "{0}時間{1}分");

    // Remove dialog & toast
    public static string RemoveTitle => T("Xóa {0}?", "Remove {0}?", "{0} を削除しますか？");
    public static string RemoveListOnly => T("Chỉ gỡ khỏi danh sách (giữ nguyên file game và save)", "Remove from library only (keeps game files and saves)", "ライブラリからのみ削除（ファイルとセーブは残ります）");
    public static string RemoveDelete => T("Xóa vĩnh viễn thư mục game khỏi ổ đĩa", "Delete game folder from disk", "ゲームフォルダをディスクから削除");
    public static string RemoveDeleteFrees => T("Xóa vĩnh viễn thư mục game (giải phóng {0})", "Delete game folder from disk (frees {0})", "ゲームフォルダを削除（{0} 解放）");
    public static string RemoveSaves => T("Xóa luôn dữ liệu save của game này", "Also delete saves for this game", "セーブデータも削除する");
    public static string RemoveSavesSize => T("Xóa luôn dữ liệu save ({0})", "Also delete saves ({0})", "セーブデータも削除（{0}）");
    public static string Cancel => T("Hủy", "Cancel", "キャンセル");
    public static string Remove => T("Gỡ bỏ", "Remove", "削除");
    public static string Delete => T("Xóa vĩnh viễn", "Delete", "完全削除");
    public static string DeleteSize => T("Xóa ({0})", "Delete ({0})", "削除 ({0})");
    public static string Undo => T("Hoàn tác", "Undo", "元に戻す");
    public static string Removed => T("Đã gỡ {0} khỏi thư viện.", "Removed {0} from library.", "{0} をライブラリから削除しました。");
    public static string Deleting => T("Đang xóa {0}…", "Deleting {0}…", "{0} を削除中…");
    public static string Deleted => T("Đã xóa {0}.", "Deleted {0}.", "{0} を削除しました。");
    public static string DeletedFreed => T("Đã xóa {0} (giải phóng {1}).", "Deleted {0} (freed {1}).", "{0} を削除しました（{1} 解放）。");
    public static string CouldNotOpen => T("Không thể mở {0}: {1}", "Could not open {0}: {1}", "{0} を開けませんでした: {1}");

    // Settings
    public static string SettingsNote => T("Thay đổi giao diện có hiệu lực ngay lập tức.", "Appearance changes apply immediately.", "外観の変更はすぐに反映されます。");
    public static string PageAppearance => T("Giao diện", "Appearance", "外観");
    public static string PageGraphics => T("Đồ họa", "Graphics", "グラフィック");
    public static string PageControls => T("Điều khiển", "Controls", "操作");
    public static string PageStorage => T("Lưu trữ", "Storage", "ストレージ");
    public static string GroupTheme => T("Chủ đề màu sắc", "Color theme", "カラーテーマ");
    public static string GroupLanguage => T("Ngôn ngữ", "Language", "言語");
    public static string GroupDisplay => T("Hiển thị", "Display", "表示");
    public static string GroupShortcuts => T("Phím tắt khi chơi", "In-game shortcuts", "プレイ中のショートカット");
    public static string GroupData => T("Dữ liệu người dùng", "User data", "ユーザーデータ");

    public static string Language => T("Ngôn ngữ giao diện", "Interface language", "表示言語");
    public static string LanguageHelp => T("Áp dụng cho màn hình thư viện và cài đặt.", "Applies to the library and settings screens.", "ライブラリと設定画面に適用されます。");

    public static string ThemeMidnight => T("Midnight Sky", "Midnight Sky", "ミッドナイトスカイ");
    public static string ThemeMidnightHelp => T("Xanh lam đêm sâu & xanh thiên thanh đặc trưng của OpenNeXAS.", "Deep cobalt night with luminous sky-cyan accents.", "OpenNeXAS標準の深い藍とシアン。");
    public static string ThemeSkyPaper => T("Sky Paper", "Sky Paper", "スカイペーパー");
    public static string ThemeSkyPaperHelp => T("Nền sáng xanh bạc nhẹ dịu cho ban ngày.", "Clean ice-blue light theme for daytime.", "明るく爽やかなライトテーマ。");
    public static string ThemeGraphite => T("Graphite", "Graphite", "グラファイト");
    public static string ThemeGraphiteHelp => T("Nền tối trung tính ít tương phản gắt.", "Neutral dark gray with cobalt accents.", "落ち着いたニュートラルダーク。");
    public static string ThemeWhite => T("White", "White", "ホワイト");
    public static string ThemeWhiteHelp => T("Nền trắng tối giản trung tính.", "Clean neutral light theme.", "シンプルなライトテーマ。");
    public static string ThemeSystem => T("Theo hệ thống", "System", "システム設定");
    public static string ThemeSystemHelp => T("Tự động đổi sáng/tối theo hệ thống.", "Follows your OS light or dark mode.", "OSのライト/ダーク設定に連動。");

    public static string Scaling => T("Tỉ lệ màn hình", "Aspect scaling", "スケーリング");
    public static string ScalingHelp => T("Giữ đúng khung hình 4:3 hoặc kéo giãn kín cửa sổ.", "Keep original 4:3 proportions or stretch to fill.", "元の4:3比率を維持するか画面いっぱいに引き伸ばします。");
    public static string ScalingUniform => T("Giữ đúng tỉ lệ 4:3", "Keep 4:3 aspect", "アスペクト比を維持 (4:3)");
    public static string ScalingFill => T("Kéo đầy cửa sổ", "Stretch to fill", "画面いっぱいに表示");
    public static string Filtering => T("Lọc ảnh khi phóng to", "Image filtering", "拡大フィルタ");
    public static string FilteringHelp => T("Mịn mượt (HighQuality) hoặc sắc nét điểm ảnh (Nearest).", "Smooth interpolation or crisp nearest-neighbor pixels.", "滑らかな補間またはドット重視のニアレストネイバー。");
    public static string FilteringSmooth => T("Mịn mượt (High Quality)", "Smooth (High Quality)", "滑らか (高品質)");
    public static string FilteringCrisp => T("Sắc nét (Nearest)", "Crisp (Nearest)", "くっきり (ニアレスト)");
    public static string StartFullscreen => T("Vào game ở chế độ toàn màn hình", "Start games in fullscreen", "フルスクリーンで起動");
    public static string StartFullscreenHelp => T("Bạn luôn có thể nhấn Alt+Enter hoặc F11 để chuyển đổi bất cứ lúc nào.", "You can always press Alt+Enter or F11 while playing.", "プレイ中いつでも Alt+Enter / F11 で切り替え可能です。");
    public static string FrameRate => T("Tốc độ khung hình", "Frame rate", "フレームレート");
    public static string FrameRateHelp => T("Nhịp của game là 60 khung hình mỗi giây, đúng như engine gốc. Theo màn hình thì mượt hơn trên màn hình tần số cao nhưng tốn CPU và pin hơn.",
        "The game's pace is 60 frames a second, as the original engine runs. The screen's rate is smoother on a fast screen but uses more processor and battery.",
        "ゲームのペースは元のエンジンと同じ毎秒60フレームです。画面に合わせると高リフレッシュレートの画面でより滑らかになりますが、CPUとバッテリーの消費が増えます。");
    public static string PaceGame => T("Nhịp của game (60 FPS)", "Game pace (60 FPS)", "ゲームのペース (60 FPS)");
    public static string PaceDisplay => T("Theo màn hình", "Match the screen", "画面に合わせる");
    public static string ShowFps => T("Hiện bộ đếm FPS", "Show FPS counter", "FPSカウンターを表示");
    public static string ShowFpsHelp => T("Hiển thị số khung hình mỗi giây ở góc trên trái khi chơi.", "Displays frames per second in the top-left corner.", "プレイ中に左上にFPSを表示します。");
    public static string On => T("Bật", "On", "オン");
    public static string Off => T("Tắt", "Off", "オフ");

    public static string SaveRoot => T("Thư mục dữ liệu & Save", "Data & saves folder", "データ・セーブフォルダ");
    public static string OpenFolder => T("Mở thư mục", "Open folder", "フォルダを開く");

    // Updates (AppUpdater, from OpenShiina)
    public static string GroupOnline => T("Trực tuyến", "Online", "オンライン");
    public static string GroupDebug => T("Gỡ lỗi", "Debug", "デバッグ");
    public static string DebugLogs => T("Ghi log gỡ lỗi", "Write debug logs", "デバッグログを書き出す");
    public static string DebugLogsHelp => T("debug.log, script.log và perf.log trong thư mục save của game, để gửi kèm khi báo lỗi. Áp dụng từ lần mở game sau.",
        "debug.log, script.log and perf.log in the game's save folder, for bug reports. Takes effect when a game is opened.",
        "ゲームのセーブフォルダに debug.log・script.log・perf.log を書き出します（不具合報告用）。次にゲームを開いたときから有効。");
    public static string CheckGitHub => T("Tìm bản cập nhật trên GitHub", "Look for updates on GitHub", "GitHubで更新を確認");
    public static string CheckGitHubHelp => T("Phiên bản mới của OpenNeXAS. Tắt: OpenNeXAS không kết nối mạng.",
        "New versions of OpenNeXAS. Off: OpenNeXAS does not go online.", "OpenNeXASの新しいバージョン。オフ：OpenNeXASはネットに接続しません。");
    public static string UpdateTitle => T("Đã có OpenNeXAS {0}", "OpenNeXAS {0} is out", "OpenNeXAS {0} が公開されました");
    public static string UpdateYouHave => T("Bạn đang dùng {0}. Những gì thay đổi:", "You have {0}. What changed:", "現在のバージョンは {0} です。変更点：");
    public static string UpdateNow => T("Cập nhật ({0})", "Update ({0})", "更新 ({0})");
    public static string UpdateLater => T("Để sau", "Later", "後で");
    public static string UpdateSkip => T("Bỏ qua bản này", "Skip this version", "このバージョンをスキップ");
    public static string UpdateDownloading => T("Đang tải… {0} / {1}", "Downloading… {0} of {1}", "ダウンロード中… {0} / {1}");
    public static string UpdateFailed => T("Cập nhật không được: {0}", "The update stopped: {0}", "更新できませんでした：{0}");
    public static string UpdateByHand => T("OpenNeXAS không tự thay được ở thư mục này: hãy tải bản mới từ trang release.",
        "OpenNeXAS cannot replace itself where it is: download the new version from its page.",
        "この場所ではOpenNeXASを置き換えられません：リリースページから新しいバージョンをダウンロードしてください。");
    public static string UpdateAllowInstall => T("Hãy cho phép OpenNeXAS cài ứng dụng ở trang vừa mở, rồi bấm Cập nhật lần nữa.",
        "Allow OpenNeXAS to install apps in the page that opened, then press Update again.",
        "開いたページでOpenNeXASにアプリのインストールを許可してから、もう一度「更新」を押してください。");

    // The games' default keys (Settings::key, 0x4081d3-0x408266); the KEY page of the game's own
    // config can change Z/X/C, F1-F7, right click, wheel, Ctrl and Shift.
    public static IReadOnlyList<(string Key, string Desc)> Shortcuts =>
    [
        ("Click / Enter / Space / Z", T("Tiếp tục hội thoại / chọn mục", "Advance text / confirm", "テキスト送り / 決定")),
        (T("Chuột phải / Esc / X", "Right click / Esc / X", "右クリック / Esc / X"), T("Ẩn hộp thoại / quay lại", "Hide the text box / back", "ウィンドウ消去 / 戻る")),
        (T("Lăn chuột lên", "Wheel up", "ホイール上"), T("Mở nhật ký thoại (Backlog)", "Open the text backlog", "バックログを開く")),
        (T("Giữ Ctrl", "Hold Ctrl", "Ctrl 長押し"), T("Tua nhanh đoạn đã đọc", "Skip read text while held", "押している間 既読スキップ")),
        ("F1", T("Ẩn màn hình (Panic)", "Panic screen", "パニック画面")),
        ("F2", T("Bật/tắt tua nhanh", "Skip on / off", "スキップ切り替え")),
        ("F3", T("Chụp màn hình (thư mục ScreenShot)", "Screenshot (ScreenShot folder)", "画面保存（ScreenShotフォルダ）")),
        ("F5 / F6 / F7", T("Màn Lưu / Tải / Cấu hình của game", "The game's Save / Load / Config", "セーブ / ロード / コンフィグ")),
        ("Alt+Enter / F11 / F4", T("Chuyển toàn màn hình / cửa sổ", "Toggle fullscreen", "フルスクリーン切り替え")),
        (T("Đóng cửa sổ (×)", "Close the window (×)", "ウィンドウを閉じる（×）"), T("Quay về Thư viện (đóng lần nữa để thoát)", "Back to the library (close again to quit)", "ライブラリに戻る（もう一度閉じると終了）")),
    ];

    // Phones and tablets: the bar of buttons beside the game (MainView.BuildTouchBar, from OpenShiina).
    public static string TouchMenu => T("Menu", "Menu", "メニュー");
    public static string TouchAuto => T("Auto", "Auto", "オート");
    public static string TouchSkip => T("Skip", "Skip", "スキップ");
    public static string TouchLog => T("Log", "Log", "ログ");
    public static string TouchExit => T("Thoát", "Exit", "終了");
    public static string TouchExitAgain => T("Thoát?", "Exit?", "終了?");
    public static string TouchPad => T("Pad", "Pad", "パッド");
    public static string TouchMode => T("Kiểu cảm ứng", "Touch mode", "タッチの方式");
    public static string TouchModeHelp => T("Chạm trực tiếp: bấm ngay chỗ chạm. Touchpad: kéo ngón tay để di chuyển con trỏ, chạm để bấm.",
        "Direct: a tap clicks where you touch. Touchpad: slide a finger to move the pointer, tap to click.",
        "直接：触れた場所をクリック。タッチパッド：指をすべらせてポインターを動かし、タップでクリック。");
    public static string TouchDirect => T("Chạm trực tiếp", "Direct touch", "直接タッチ");
    public static string TouchTouchpad => T("Touchpad", "Touchpad", "タッチパッド");
    public static string TouchpadSpeed => T("Tốc độ con trỏ", "Pointer speed", "ポインターの速さ");
    public static string TouchpadSpeedHelp => T("Dùng cho kiểu touchpad.", "For the touchpad mode.", "タッチパッド用です。");
    public static string GroupTouchpad => T("Khi dùng touchpad", "As a touchpad", "タッチパッドの操作");
    public static IReadOnlyList<(string Key, string Desc)> TouchpadControls =>
    [
        (T("Kéo", "Slide", "すべらせる"), T("Di chuyển con trỏ", "Move the pointer", "ポインターを動かす")),
        (T("Chạm", "Tap", "タップ"), T("Bấm chuột trái tại con trỏ", "Left click where the pointer is", "ポインターの位置で左クリック")),
        (T("Chạm 2 ngón", "Two-finger tap", "2本指でタップ"), T("Bấm chuột phải", "Right click", "右クリック")),
        (T("Chạm rồi kéo", "Tap, then slide", "タップしてすべらせる"), T("Chạm một cái, chạm lại ngay và kéo: kéo thanh trượt, thanh cuộn",
            "Tap, touch again at once and slide: drag sliders and scroll bars", "タップしてすぐもう一度触れて動かす：スライダー・スクロールバー")),
        ("Pad", T("Đổi giữa touchpad và chạm trực tiếp", "Switch between touchpad and direct touch", "タッチパッドと直接タッチの切り替え")),
    ];
    public static string GroupTouch => T("Điều khiển cảm ứng", "Touch controls", "タッチ操作");
    public static IReadOnlyList<(string Key, string Desc)> TouchControls =>
    [
        (T("Chạm", "Tap", "タップ"), T("Tiếp tục hội thoại / chọn mục", "Advance text / confirm", "テキスト送り / 決定")),
        (T("Giữ / kéo", "Hold / drag", "長押し / ドラッグ"), T("Giữ chuột trái / kéo thanh trượt, thanh cuộn; khi đọc truyện, kéo chỉ di chuyển con trỏ", "Hold the left button / drag sliders and scroll bars; while reading, a drag only moves the pointer", "左ボタンを押し続ける / スライダー・スクロールバーを動かす。本文中はポインターだけが動きます")),
        (T("Vuốt 2 ngón lên/xuống", "Two fingers up / down", "2本指で上下"), T("Như lăn chuột: mở và cuộn nhật ký thoại", "As the wheel: open and scroll the backlog", "ホイールと同じ：バックログを開く・スクロール")),
        ("Menu", T("Lần 1: thanh điều khiển (Lưu/Tải/Cấu hình…), lần 2: thanh hệ thống (Title/Thoát), lần 3: đóng; trong màn hệ thống: quay lại",
            "1st: the control bar (Save / Load / Config…), 2nd: the system bar (Title / Exit), 3rd: close; in a system screen: back",
            "1回目：コントロールバー（セーブ・ロード・コンフィグ…）、2回目：システムバー（タイトル・終了）、3回目：閉じる；システム画面では戻る")),
        (T("Nút Back", "Back", "戻る"), T("Như chuột phải: ẩn hộp thoại / quay lại", "As a right click: hide the text box / back", "右クリックと同じ：ウィンドウ消去 / 戻る")),
        ("Auto", T("Bật/tắt tự động chạy chữ", "Auto mode on / off", "オートモード切り替え")),
        ("Skip", T("Giữ để tua nhanh đoạn đã đọc", "Hold to skip read text", "押している間 既読スキップ")),
        ("Log", T("Mở / đóng nhật ký thoại", "Open / close the text backlog", "バックログを開く / 閉じる")),
        (T("Thoát", "Exit", "終了"), T("Chạm hai lần để về Thư viện", "Tap twice to go back to the library", "2回タップでライブラリに戻る")),
        ("› / ‹", T("Thu gọn / mở thanh nút", "Fold / unfold the bar", "バーをたたむ / 開く")),
    ];
}
