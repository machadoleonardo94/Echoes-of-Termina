package org.echoesoftermina.companion;

import android.os.Bundle;
import com.getcapacitor.BridgeActivity;

public class MainActivity extends BridgeActivity {
    @Override
    public void onCreate(Bundle savedInstanceState) {
        registerPlugin(MaskUploadPlugin.class);
        super.onCreate(savedInstanceState);
    }
}
