package org.cpap.anyplayer;

import android.content.Intent;

import org.qtproject.qt.android.bindings.QtActivity;

/**
 * QtActivity 子类：把 SAF 文件选择结果转交给 CpapFilePicker。
 */
public class CpapActivity extends QtActivity {
    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (CpapFilePicker.handleResult(this, requestCode, resultCode, data)) return;
        super.onActivityResult(requestCode, resultCode, data);
    }
}
