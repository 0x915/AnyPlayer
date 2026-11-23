package org.cpap.anyplayer;

import android.content.Context;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

/**
 * 把 SAF 的 content:// URI 打开为文件描述符；mpv 通过 /proc/self/fd/N 读取。
 */
public final class CpapContentUri {
    public static int openFd(Context context, String uri) {
        ParcelFileDescriptor pfd = null;
        try {
            pfd = context.getContentResolver().openFileDescriptor(Uri.parse(uri), "r");
            if (pfd == null) return -1;
            return pfd.detachFd();
        } catch (Exception e) {
            return -1;
        } finally {
            if (pfd != null) {
                try {
                    pfd.close();
                } catch (Exception ignored) {
                }
            }
        }
    }
}
