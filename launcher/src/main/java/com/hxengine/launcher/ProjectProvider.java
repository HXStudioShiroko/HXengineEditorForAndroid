package com.hxengine.launcher;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;

import java.io.File;
import java.io.FileNotFoundException;

/**
 * Exposes launcher-private projects under /data/data/<launcher>/files/projects.
 * The editor reads them through this provider; it cannot open another app's
 * private directory directly.
 */
public class ProjectProvider extends ContentProvider {
    public static final String AUTHORITY = "com.hxengine.launcher.projects";
    public static final Uri BASE = Uri.parse("content://" + AUTHORITY);

    public static File projectsDir(Context context) {
        File dir = new File(context.getFilesDir(), "projects");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    @Override public boolean onCreate() { return true; }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs,
                        String sortOrder) {
        MatrixCursor cursor = new MatrixCursor(new String[]{"_display_name", "relative", "size"});
        Context context = getContext();
        if (context == null) return cursor;
        File root = projectsDir(context);
        walk(root, root, cursor);
        return cursor;
    }

    private void walk(File root, File current, MatrixCursor cursor) {
        File[] children = current.listFiles();
        if (children == null) return;
        for (File child : children) {
            if (child.isDirectory()) {
                walk(root, child, cursor);
            } else {
                String relative = root.toURI().relativize(child.toURI()).getPath();
                cursor.addRow(new Object[]{child.getName(), relative, child.length()});
            }
        }
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        Context context = getContext();
        if (context == null) throw new FileNotFoundException("no context");
        String path = uri.getQueryParameter("path");
        if (path == null) throw new FileNotFoundException("path");
        try {
            File root = projectsDir(context).getCanonicalFile();
            File target = new File(root, path).getCanonicalFile();
            if (!target.getPath().startsWith(root.getPath() + File.separator)) {
                throw new FileNotFoundException("outside projects");
            }
            if (target.getParentFile() != null) target.getParentFile().mkdirs();
            int flags = mode != null && mode.startsWith("w")
                    ? ParcelFileDescriptor.MODE_WRITE_ONLY | ParcelFileDescriptor.MODE_CREATE
                            | ParcelFileDescriptor.MODE_TRUNCATE
                    : ParcelFileDescriptor.MODE_READ_ONLY;
            return ParcelFileDescriptor.open(target, flags);
        } catch (Exception error) {
            throw new FileNotFoundException(error.toString());
        }
    }

    @Override public String getType(Uri uri) { return "application/octet-stream"; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) { return 0; }
}
