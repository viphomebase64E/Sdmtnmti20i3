package org.tmnt2003.port;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.os.Process;

import org.libsdl.app.SDLActivity;

/** The SDL activity of the port: SDLActivity plus the fatal-error dialog the runtime calls through JNI (rt/plat_sdl.c). */
public class TMNTActivity extends SDLActivity {
    /** Called from native code (plat_fatal): a message box whose OK button ends the app. */
    public void showFatalMessage(final String message) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                new AlertDialog.Builder(TMNTActivity.this)
                        .setTitle(R.string.app_name)
                        .setMessage(message)
                        .setCancelable(false)
                        .setPositiveButton(android.R.string.ok, new DialogInterface.OnClickListener() {
                            @Override
                            public void onClick(DialogInterface dialog, int which) {
                                finish();
                                Process.killProcess(Process.myPid());
                            }
                        })
                        .show();
            }
        });
    }
}
