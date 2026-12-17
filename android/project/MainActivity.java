package org.waterengine.project;

import android.app.Activity;
import android.content.res.AssetManager;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.IOException;

/** Installation and Android native project diagnostic, not a graphical Runner. */
public final class MainActivity extends Activity {
    static { System.loadLibrary("waterengine_project"); }
    private static native String nativeVerify(String game, String save);
    private static native void nativeForeground(boolean active);

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        TextView view = new TextView(this);
        view.setGravity(Gravity.CENTER);
        view.setText("WaterEngine: checking packaged project");
        view.setOnApplyWindowInsetsListener((v, i) -> {
            v.setPadding(i.getSystemWindowInsetLeft(), i.getSystemWindowInsetTop(),
                         i.getSystemWindowInsetRight(), i.getSystemWindowInsetBottom());
            return i;
        });
        setContentView(view);
        new Thread(() -> {
            String text;
            try {
                final File game = new File(getFilesDir(), "project");
                final File save = new File(getFilesDir(), "saves");
                install(getAssets(), "project", game);
                text = nativeVerify(game.getPath(), save.getPath());
            } catch (Exception ex) { text = "ANDROID_PROJECT_CHECK_ERROR " + ex.getMessage(); }
            final String result = text;
            runOnUiThread(() -> { if (!isFinishing() && !isDestroyed()) view.setText(result); });
        }, "waterengine-project-check").start();
    }

    @Override protected void onResume() { super.onResume(); nativeForeground(true); }
    @Override protected void onPause() { nativeForeground(false); super.onPause(); }

    static void install(AssetManager assets, String path, File target) throws IOException {
        final String[] children = assets.list(path);
        if (children != null && children.length > 0) {
            if (!target.isDirectory() && !target.mkdirs()) throw new IOException("cannot create project directory");
            for (String name : children) {
                if (name.equals(".") || name.equals("..") || name.contains("/") || name.contains("\\"))
                    throw new IOException("invalid asset name");
                install(assets, path + "/" + name, new File(target, name));
            }
            return;
        }
        final File tmp = File.createTempFile(".asset-", ".tmp", target.getParentFile());
        try {
            try (InputStream in = assets.open(path); FileOutputStream out = new FileOutputStream(tmp)) {
                byte[] block = new byte[32768];
                int bytes;
                while ((bytes = in.read(block)) != -1) out.write(block, 0, bytes);
            }
            if (!tmp.renameTo(target)) throw new IOException("cannot commit " + path);
        } finally {
            if (tmp.exists()) tmp.delete();
        }
    }
}
