package com.hxengine.launcher;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Serves the bundled editor APK to PackageInstaller without exposing a file://
 * path (which Android 7+ forbids).
 */
public class ApkProvider extends ContentProvider {
    public static final String AUTHORITY = "com.hxengine.launcher.apk";
    public static final Uri EDITOR_APK = Uri.parse("content://" + AUTHORITY + "/editor.apk");
    private static final String ASSET = "editor.apk";

    @Override public boolean onCreate() { return true; }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws java.io.FileNotFoundException {
        Context context = getContext();
        if (context == null) throw new java.io.FileNotFoundException("no context");
        File target = new File(context.getCacheDir(), "editor-payload.apk");
        try (InputStream in = context.getAssets().open(ASSET);
             OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[128 * 1024];
            int read;
            while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
        } catch (IOException error) {
            throw new java.io.FileNotFoundException("embedded editor missing: " + error.getMessage());
        }
        return ParcelFileDescriptor.open(target, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs,
                                  String sortOrder) { return null; }
    @Override public String getType(Uri uri) { return "application/vnd.android.package-archive"; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { return 0; }
}
