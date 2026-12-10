package app.pengu.island;

import android.app.Activity;
import android.content.Context;

import com.google.mlkit.vision.barcode.common.Barcode;
import com.google.mlkit.vision.codescanner.GmsBarcodeScanner;
import com.google.mlkit.vision.codescanner.GmsBarcodeScannerOptions;
import com.google.mlkit.vision.codescanner.GmsBarcodeScanning;

// Scans a friend's QR code with Google's code scanner from Play services.
// The scanner brings its own camera screen, so Pengu needs no camera
// permission. Results go back to C++ (src/scanner.cpp), which registers
// the native methods.
public final class Scanner {
    private Scanner() {}

    static native void onScanned(String text);
    static native void onFailed();

    // Called from C++ with the app's context (the activity).
    public static void scan(Context context) {
        Runnable start = () -> {
            try {
                GmsBarcodeScannerOptions options = new GmsBarcodeScannerOptions.Builder()
                        .setBarcodeFormats(Barcode.FORMAT_QR_CODE)
                        .enableAutoZoom()
                        .build();
                GmsBarcodeScanner scanner = GmsBarcodeScanning.getClient(context, options);
                // Closing the scanner without a code reports nothing.
                scanner.startScan()
                        .addOnSuccessListener(barcode -> {
                            String text = barcode.getRawValue();
                            if (text != null)
                                onScanned(text);
                            else
                                onFailed();
                        })
                        .addOnFailureListener(e -> onFailed());
            } catch (RuntimeException e) {
                onFailed();
            }
        };
        if (context instanceof Activity)
            ((Activity) context).runOnUiThread(start);
        else
            start.run();
    }
}
