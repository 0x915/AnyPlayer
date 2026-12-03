package org.cpap.anyplayer;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;

/**
 * 系统文件选择器（SAF）：保证在 scoped storage 下也能拿到可读的文件。
 * 返回 content:// URI，由原生层通过 /proc/self/fd/N 交给 mpv。
 */
public final class CpapFilePicker {
    private static final int REQUEST_CODE = 0x43504150; // "CPAP"

    public static void open(Activity activity) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {
            "video/*", "audio/*", "application/octet-stream"
        });
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                        | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        activity.startActivityForResult(intent, REQUEST_CODE);
    }

    public static boolean handleResult(Activity activity, int requestCode,
                                       int resultCode, Intent data) {
        if (requestCode != REQUEST_CODE) return false;
        if (resultCode == Activity.RESULT_OK && data != null && data.getData() != null) {
            Uri uri = data.getData();
            try {
                activity.getContentResolver().takePersistableUriPermission(
                    uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            } catch (Exception ignored) {
            }
            nativeOnFilePicked(uri.toString());
        }
        return true;
    }

    private static native void nativeOnFilePicked(String uri);
}
