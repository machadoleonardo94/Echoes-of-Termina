package org.echoesoftermina.companion;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import androidx.activity.result.ActivityResult;
import com.getcapacitor.JSArray;
import com.getcapacitor.JSObject;
import com.getcapacitor.Plugin;
import com.getcapacitor.PluginCall;
import com.getcapacitor.PluginMethod;
import com.getcapacitor.annotation.ActivityCallback;
import com.getcapacitor.annotation.CapacitorPlugin;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.UUID;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Picks files with the system picker and streams them to the mask as multipart/form-data. */
@CapacitorPlugin(name = "MaskUpload")
public class MaskUploadPlugin extends Plugin {

    private static final int CONNECT_TIMEOUT_MS = 15_000;
    // The mask answers only after the file is on the card, which can lag well behind.
    private static final int REPLY_TIMEOUT_MS = 120_000;
    private static final int PROGRESS_EVERY_MS = 250;

    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private volatile HttpURLConnection active;
    private volatile boolean cancelled;

    @PluginMethod
    public void pick(PluginCall call) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT)
            .addCategory(Intent.CATEGORY_OPENABLE)
            .setType("*/*") // .echoes and .chart files have no registered type
            .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        startActivityForResult(call, intent, "picked");
    }

    @ActivityCallback
    private void picked(PluginCall call, ActivityResult result) {
        if (call == null) return;
        JSArray files = new JSArray();
        Intent data = result.getData();
        if (result.getResultCode() == Activity.RESULT_OK && data != null) {
            ClipData many = data.getClipData();
            if (many != null) {
                for (int i = 0; i < many.getItemCount(); i++) files.put(describe(many.getItemAt(i).getUri()));
            } else if (data.getData() != null) {
                files.put(describe(data.getData()));
            }
        }
        call.resolve(new JSObject().put("files", files));
    }

    private JSObject describe(Uri uri) {
        String name = "file";
        long size = -1;
        try (Cursor c = getContext().getContentResolver().query(uri, null, null, null, null)) {
            if (c != null && c.moveToFirst()) {
                int n = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                int s = c.getColumnIndex(OpenableColumns.SIZE);
                if (n >= 0 && !c.isNull(n)) name = c.getString(n);
                if (s >= 0 && !c.isNull(s)) size = c.getLong(s);
            }
        }
        return new JSObject().put("uri", uri.toString()).put("name", name).put("size", size);
    }

    @PluginMethod
    public void upload(PluginCall call) {
        String url = call.getString("url");
        String uri = call.getString("uri");
        String name = call.getString("name");
        // Not getLong(): it returns null when the bridge delivers the number as an Integer.
        long size = call.getData().optLong("size", -1);
        if (url == null || uri == null || name == null || size < 0) {
            call.reject("Missing file details");
            return;
        }
        cancelled = false;
        worker.execute(() -> {
            try {
                call.resolve(send(url, Uri.parse(uri), name, size));
            } catch (Exception e) {
                call.reject(cancelled ? "Upload cancelled" : "The connection to the mask was lost", e);
            } finally {
                active = null;
            }
        });
    }

    @PluginMethod
    public void cancel(PluginCall call) {
        cancelled = true;
        HttpURLConnection c = active;
        // disconnect() closes a socket another thread may be blocked on; keep it off the UI thread.
        if (c != null) new Thread(c::disconnect).start();
        call.resolve();
    }

    private JSObject send(String url, Uri uri, String name, long size) throws IOException {
        String boundary = "echoes-" + UUID.randomUUID();
        String safeName = name.replaceAll("[\"\\r\\n]", "_");
        byte[] head = ("--" + boundary + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"" + safeName
            + "\"\r\nContent-Type: application/octet-stream\r\n\r\n").getBytes(StandardCharsets.UTF_8);
        byte[] tail = ("\r\n--" + boundary + "--\r\n").getBytes(StandardCharsets.UTF_8);

        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        active = c;
        try (InputStream in = getContext().getContentResolver().openInputStream(uri)) {
            if (in == null) throw new IOException("The file could not be opened");
            c.setRequestMethod("POST");
            c.setDoOutput(true);
            c.setConnectTimeout(CONNECT_TIMEOUT_MS);
            c.setReadTimeout(REPLY_TIMEOUT_MS);
            c.setRequestProperty("Content-Type", "multipart/form-data; boundary=" + boundary);
            c.setFixedLengthStreamingMode(head.length + size + tail.length);
            try (OutputStream out = c.getOutputStream()) {
                out.write(head);
                byte[] buffer = new byte[16 * 1024];
                long sent = 0;
                long lastReport = 0;
                int n;
                while ((n = in.read(buffer)) > 0) {
                    if (cancelled) throw new IOException("cancelled");
                    out.write(buffer, 0, n);
                    sent += n;
                    long now = System.currentTimeMillis();
                    if (now - lastReport >= PROGRESS_EVERY_MS || sent == size) {
                        lastReport = now;
                        notifyListeners("progress", new JSObject().put("sent", sent).put("total", size));
                    }
                }
                out.write(tail);
            }
            int status = c.getResponseCode();
            return new JSObject().put("status", status).put("body", read(status < 400 ? c.getInputStream() : c.getErrorStream()));
        } finally {
            c.disconnect();
        }
    }

    private static String read(InputStream in) throws IOException {
        if (in == null) return "";
        try (InputStream body = in; ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] buffer = new byte[1024];
            int n;
            while ((n = body.read(buffer)) > 0 && out.size() < 4096) out.write(buffer, 0, n);
            return out.toString("UTF-8");
        }
    }

    @Override
    protected void handleOnDestroy() {
        cancelled = true;
        worker.shutdownNow();
    }
}
