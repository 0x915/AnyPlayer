package org.cpap.anyplayer;

import android.app.Activity;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.ViewGroup;

/**
 * 原生视频平面：在 Qt 内容之上添加全屏 SurfaceView，并把 Surface 交给 mpv（--wid）。
 * 仅用于 Android 原生视频输出（GLES / Vulkan）。
 */
public final class CpapVideoSurface implements SurfaceHolder.Callback {
    private static volatile Surface sSurface;
    private static volatile SurfaceView sView;

    public static SurfaceView create(Activity activity, long timeoutMs) {
        if (sView != null && sSurface != null) return sView;

        final SurfaceView view = new SurfaceView(activity);
        view.getHolder().addCallback(new CpapVideoSurface());
        activity.runOnUiThread(() -> {
            activity.addContentView(view, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT));
            sView = view;
        });

        final long deadline = System.currentTimeMillis() + timeoutMs;
        while (sSurface == null && System.currentTimeMillis() < deadline) {
            try {
                Thread.sleep(20);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                break;
            }
        }
        return sView;
    }

    public static Surface surface() { return sSurface; }

    public static int width() { return sView == null ? 0 : sView.getWidth(); }

    public static int height() { return sView == null ? 0 : sView.getHeight(); }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        sSurface = holder.getSurface();
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        sSurface = holder.getSurface();
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        sSurface = null;
    }
}
