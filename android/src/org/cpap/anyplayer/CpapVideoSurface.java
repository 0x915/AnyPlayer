package org.cpap.anyplayer;

import android.app.Activity;
import android.graphics.PixelFormat;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;

/**
 * 原生视频平面：在 Qt 内容之下添加全屏 SurfaceView，并把 Surface 交给 mpv（--wid）。
 *
 * 合成方式：
 *   - QtSurface 提升为 media overlay（在视频 SurfaceView 之上），并保留 alpha；
 *   - QML 窗口背景设为透明，视频区不画底色；
 *   - 这样视频在下、QML 控件在上，按钮/进度条/侧栏仍可交互。
 */
public final class CpapVideoSurface implements SurfaceHolder.Callback {
    private static volatile Surface sSurface;
    private static volatile SurfaceView sView;

    public static SurfaceView create(Activity activity, long timeoutMs) {
        if (sView != null && sSurface != null) return sView;

        final SurfaceView view = new SurfaceView(activity);
        view.getHolder().addCallback(new CpapVideoSurface());
        view.getHolder().setFormat(PixelFormat.RGBA_8888);

        activity.runOnUiThread(() -> {
            ViewGroup content = activity.findViewById(android.R.id.content);
            if (content == null) return;

            // Qt 的 UI Surface 放到视频之上，并保留 alpha 通道
            SurfaceView qtSurface = findQtSurface(content);
            if (qtSurface != null) {
                qtSurface.setZOrderMediaOverlay(true);
                qtSurface.getHolder().setFormat(PixelFormat.RGBA_8888);
            }

            // 视频 SurfaceView 放在最底层
            content.addView(view, 0, new ViewGroup.LayoutParams(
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

    private static SurfaceView findQtSurface(View root) {
        if (root instanceof SurfaceView
            && root.getClass().getName().contains("QtSurface")) {
            return (SurfaceView) root;
        }
        if (root instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) root;
            for (int i = 0; i < group.getChildCount(); ++i) {
                SurfaceView found = findQtSurface(group.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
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
