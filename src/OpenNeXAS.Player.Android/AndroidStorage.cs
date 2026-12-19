// The device's shared storage (as in OpenShiina): the games are read there as plain files, and the
// player's data (library, settings, saves) is kept there too, where any file manager and a computer
// over USB see it. Both need all files access from Android 11, the storage permissions before.

using Android.Content;
using Android.Content.PM;
using Android.Provider;
using OpenNeXAS.Player.UI;
using AndroidEnvironment = Android.OS.Environment;
using AndroidPermission = Android.Manifest.Permission;

namespace OpenNeXAS.Player.Android;

public static class AndroidStorage
{
    private static string Shared => AndroidEnvironment.ExternalStorageDirectory?.AbsolutePath ?? "/storage/emulated/0";

    /// <summary>Game folders are looked up here: /sdcard/OpenNeXAS/&lt;game&gt;/*.pac.</summary>
    public static string GamesRoot => Path.Combine(Shared, "OpenNeXAS");

    // A folder of its own among the games: a game's saves are in a folder with the game folder's name.
    private static string SharedData => Path.Combine(GamesRoot, "Saves");

    public static bool HasSharedAccess(Context context) =>
        OperatingSystem.IsAndroidVersionAtLeast(30)
            ? AndroidEnvironment.IsExternalStorageManager
            : context.CheckSelfPermission(AndroidPermission.ReadExternalStorage) == Permission.Granted
              && context.CheckSelfPermission(AndroidPermission.WriteExternalStorage) == Permission.Granted;

    /// <summary>
    /// Puts the player's data in the shared storage once the app may write there; until then it is
    /// in the app's private folder, and is copied over. True when the folder changed.
    /// </summary>
    public static bool UseSharedData(Context context)
    {
        if (PlayerData.Root != null || !HasSharedAccess(context)) return false;
        string own = PlayerUiSettings.AppDataDir;
        string used = PlayerData.UseShared(own, SharedData);
        if (used == own) return false;
        PlayerData.Root = used;
        return true;
    }

    /// <summary>Shows a folder of the shared storage in Android's Files; false when it cannot.</summary>
    public static bool OpenFolder(string path)
    {
        string full = Path.GetFullPath(path);
        if (MainActivity.Current is not { } activity || !full.StartsWith(Shared + "/", StringComparison.Ordinal))
            return false;
        try
        {
            var uri = DocumentsContract.BuildDocumentUri("com.android.externalstorage.documents", "primary:" + full[(Shared.Length + 1)..]);
            var intent = new Intent(Intent.ActionView);
            intent.SetDataAndType(uri, DocumentsContract.Document.MimeTypeDir);
            intent.AddFlags(ActivityFlags.NewTask);
            activity.StartActivity(intent);
            return true;
        }
        catch (Exception e) when (e is ActivityNotFoundException or Java.Lang.Exception)
        {
            return false;
        }
    }
}
