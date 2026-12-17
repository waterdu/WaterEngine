package org.waterengine.debug;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.TextView;

public final class MainActivity extends Activity {
    static {
        System.loadLibrary("waterengine");
    }

    private static native String coreVersion();

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        TextView version = new TextView(this);
        version.setGravity(Gravity.CENTER);
        version.setTextSize(30);
        version.setText("WaterEngine " + coreVersion());
        setContentView(version);
    }
}
