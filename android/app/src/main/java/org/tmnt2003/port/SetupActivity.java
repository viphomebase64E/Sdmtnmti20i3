package org.tmnt2003.port;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * The launcher: starts the game (TMNTActivity) when the game folder is set up, or helps the user pick it.
 *
 * The folder is the output of tools/make_android_files.py (tmnt_code.so, TMNT_EN.EXE, TMNT.DAT, TMNT_V00..02.DAT,
 * bgm.afs, se.afs, voice.afs) and can live anywhere on the shared storage. The choice is saved to gamedir.txt in the
 * app's own files dir; rt/plat_sdl.c reads the same file at start-up. With "All files access" (Android 11+) the game
 * reads the folder in place — nothing is copied.
 */
public class SetupActivity extends Activity {
    /** What the game folder must hold (tools/make_android_files.py output). */
    private static final String[] REQUIRED = { "tmnt_code.so", "TMNT_EN.EXE", "TMNT.DAT", "TMNT_V00.DAT",
            "TMNT_V01.DAT", "TMNT_V02.DAT", "bgm.afs", "se.afs", "voice.afs" };

    private File browseDir;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        File dir = gameDir();
        if (hasGame(dir)) {
            startGame();
            return;
        }
        if (!storageReady()) {
            askStoragePermission();
            return;
        }
        showWelcome();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // Back from the "All files access" settings screen: continue where we left off.
        if (getIntent().getBooleanExtra("after_permission", false) && storageReady()) {
            getIntent().putExtra("after_permission", false);
            File dir = gameDir();
            if (hasGame(dir)) {
                startGame();
            } else {
                showWelcome();
            }
        }
    }

    // ----------------------------------------------------------------- state ---

    /** The chosen game folder, or the app's own files dir when none is chosen (where the game also looks first). */
    File gameDir() {
        File base = null;
        try {
            base = getExternalFilesDir(null);
        } catch (Throwable ignored) {
        }
        if (base == null) base = getFilesDir();
        File pick = new File(base, "gamedir.txt");
        if (pick.isFile()) {
            BufferedReader r = null;
            try {
                r = new BufferedReader(new FileReader(pick));
                String line = r.readLine();
                if (line != null) {
                    File dir = new File(line.trim());
                    if (dir.isDirectory()) return dir;
                }
            } catch (IOException ignored) {
            } finally {
                if (r != null) try {
                    r.close();
                } catch (IOException ignored) {
                }
            }
        }
        return base;
    }

    private static boolean hasGame(File dir) {
        return dir != null && new File(dir, "tmnt_code.so").isFile() && new File(dir, "TMNT_EN.EXE").isFile();
    }

    private void saveGameDir(File dir) {
        File base = getExternalFilesDir(null);
        if (base == null) base = getFilesDir();
        FileWriter w = null;
        try {
            w = new FileWriter(new File(base, "gamedir.txt"));
            w.write(dir.getAbsolutePath() + "\n");
        } catch (IOException e) {
            Toast.makeText(this, "Cannot write gamedir.txt: " + e.getMessage(), Toast.LENGTH_LONG).show();
        } finally {
            if (w != null) try {
                w.close();
            } catch (IOException ignored) {
            }
        }
    }

    private void startGame() {
        startActivity(new Intent(this, TMNTActivity.class));
        finish();
    }

    // ------------------------------------------------------------ permission ---

    private boolean storageReady() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        if (Build.VERSION.SDK_INT >= 23)
            return checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE)
                    == PackageManager.PERMISSION_GRANTED;
        return true;
    }

    private void askStoragePermission() {
        if (Build.VERSION.SDK_INT >= 30) {
            new AlertDialog.Builder(this)
                    .setTitle(R.string.app_name)
                    .setMessage(R.string.setup_permission)
                    .setCancelable(false)
                    .setPositiveButton(R.string.setup_permission_go, new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dialog, int which) {
                            getIntent().putExtra("after_permission", true);
                            try {
                                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                        Uri.parse("package:" + getPackageName())));
                            } catch (Exception e) {
                                startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                            }
                        }
                    })
                    .setNegativeButton(android.R.string.cancel, new DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(DialogInterface dialog, int which) {
                            finish();
                        }
                    })
                    .show();
        } else if (Build.VERSION.SDK_INT >= 23) {
            requestPermissions(new String[] { android.Manifest.permission.WRITE_EXTERNAL_STORAGE }, 1);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        if (requestCode == 1 && grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED) {
            showWelcome();
        } else if (requestCode == 1) {
            askStoragePermission();
        }
    }

    // ------------------------------------------------------------------- UI ---

    private void showWelcome() {
        File dir = gameDir();
        String missing = missingFiles(dir);
        new AlertDialog.Builder(this)
                .setTitle(R.string.app_name)
                .setMessage(missing == null ? getString(R.string.setup_ready)
                        : getString(R.string.setup_message) + "\n\n" + getString(R.string.setup_missing, missing))
                .setCancelable(false)
                .setPositiveButton(R.string.setup_select, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        openBrowser();
                    }
                })
                .setNeutralButton(R.string.setup_how, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        new AlertDialog.Builder(SetupActivity.this)
                                .setTitle(R.string.setup_how)
                                .setMessage(R.string.setup_how_text)
                                .setPositiveButton(android.R.string.ok, null)
                                .show();
                    }
                })
                .setNegativeButton(android.R.string.cancel, new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        finish();
                    }
                })
                .show();
    }

    /** null when the folder has everything, otherwise a comma-separated list of what is missing. */
    private static String missingFiles(File dir) {
        if (dir == null) return "folder";
        List<String> missing = new ArrayList<>();
        for (String name : REQUIRED)
            if (!new File(dir, name).isFile()) missing.add(name);
        return missing.isEmpty() ? null : join(missing);
    }

    private static String join(List<String> names) {
        StringBuilder b = new StringBuilder();
        for (String n : names) {
            if (b.length() > 0) b.append(", ");
            b.append(n);
        }
        return b.toString();
    }

    // --------------------------------------------------------------- browser ---

    private void openBrowser() {
        browseDir = Environment.getExternalStorageDirectory();
        showBrowser();
    }

    private void showBrowser() {
        final File here = browseDir;
        File[] listed = here.listFiles();
        final List<File> dirs = new ArrayList<>();
        if (listed != null) {
            Arrays.sort(listed);
            for (File f : listed)
                if (f.isDirectory() && !f.getName().startsWith(".")) dirs.add(f);
        }
        List<String> names = new ArrayList<>();
        names.add("[Select this folder]");
        for (File f : dirs) names.add(f.getName() + "/");

        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(here.getAbsolutePath())
                .setItems(names.toArray(new String[0]), new DialogInterface.OnClickListener() {
                    @Override
                    public void onClick(DialogInterface dialog, int which) {
                        if (which == 0) {
                            pickFolder(here);
                        } else {
                            browseDir = dirs.get(which - 1);
                            showBrowser();
                        }
                    }
                })
                .setNegativeButton(android.R.string.cancel, null);
        if (here.getParentFile() != null) {
            b.setNeutralButton("Up", new DialogInterface.OnClickListener() {
                @Override
                public void onClick(DialogInterface dialog, int which) {
                    browseDir = here.getParentFile();
                    showBrowser();
                }
            });
        }
        b.show();
    }

    private void pickFolder(File dir) {
        String missing = missingFiles(dir);
        if (missing != null) {
            new AlertDialog.Builder(this)
                    .setTitle(R.string.app_name)
                    .setMessage(getString(R.string.setup_missing, missing)
                            + "\n\n" + getString(R.string.setup_how_text))
                    .setPositiveButton(android.R.string.ok, null)
                    .show();
            return;
        }
        saveGameDir(dir);
        startGame();
    }
}
