package com.hxengine.editor;

import android.content.ContentResolver;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

/**
 * Bridges the editor's private project directory with the launcher's
 * /data/data/<launcher>/files/projects directory through its ContentProvider.
 * Android does not allow one app to open another app's private files directly.
 */
public final class LauncherProjects {
    public static final String AUTHORITY = "com.hxengine.launcher.projects";
    private LauncherProjects() {}

    /** Copies the launcher's newest project into editor storage, if present. */
    public static File importFromLauncher(Context context, File fallback) {
        try {
            ContentResolver resolver = context.getContentResolver();
            Uri base = Uri.parse("content://" + AUTHORITY);
            Cursor cursor = resolver.query(base, null, null, null, null);
            if (cursor == null) return fallback;
            String project = null;
            List<String> files = new ArrayList<>();
            try {
                int nameIndex = cursor.getColumnIndex("_display_name");
                int pathIndex = cursor.getColumnIndex("relative");
                while (cursor.moveToNext()) {
                    String relative = pathIndex >= 0 ? cursor.getString(pathIndex) : null;
                    String name = nameIndex >= 0 ? cursor.getString(nameIndex) : null;
                    if ("main.hxproj".equals(name) && relative != null) {
                        project = relative.substring(0, Math.max(0, relative.length() - "main.hxproj".length()));
                        break;
                    }
                }
            } finally {
                cursor.close();
            }
            if (project == null || project.isEmpty()) return fallback;
            Cursor all = resolver.query(base, null, null, null, null);
            if (all != null) {
                try {
                    int pathIndex = all.getColumnIndex("relative");
                    while (all.moveToNext()) {
                        String relative = pathIndex >= 0 ? all.getString(pathIndex) : null;
                        if (relative != null && relative.startsWith(project)) files.add(relative);
                    }
                } finally {
                    all.close();
                }
            }
            File destination = new File(context.getFilesDir(), "projects/launcher_project");
            delete(destination);
            for (String relative : files) {
                String local = relative.substring(project.length());
                File target = new File(destination, local);
                File parent = target.getParentFile();
                if (parent != null) parent.mkdirs();
                Uri fileUri = base.buildUpon().appendQueryParameter("path", relative).build();
                try (InputStream in = resolver.openInputStream(fileUri);
                     OutputStream out = new FileOutputStream(target)) {
                    if (in == null) continue;
                    byte[] buffer = new byte[128 * 1024];
                    int read;
                    while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
                }
            }
            return new File(destination, "main.hxproj").isFile() ? destination : fallback;
        } catch (Exception ignored) {
            return fallback;
        }
    }

    /** Writes the edited project back to the launcher's private project folder. */
    public static void exportToLauncher(Context context, File project, String name) {
        try {
            ContentResolver resolver = context.getContentResolver();
            Uri base = Uri.parse("content://" + AUTHORITY);
            exportTree(resolver, base, project, project, name);
        } catch (Exception ignored) {
        }
    }

    private static void exportTree(ContentResolver resolver, Uri base, File root, File current, String project)
            throws IOException {
        File[] children = current.listFiles();
        if (children == null) return;
        for (File child : children) {
            if (child.isDirectory()) {
                exportTree(resolver, base, root, child, project);
                continue;
            }
            String relative = root.toURI().relativize(child.toURI()).getPath();
            String providerPath = project + "/" + relative;
            Uri uri = base.buildUpon().appendQueryParameter("path", providerPath).build();
            try (InputStream in = new java.io.FileInputStream(child);
                 OutputStream out = resolver.openOutputStream(uri)) {
                if (out == null) continue;
                byte[] buffer = new byte[128 * 1024];
                int read;
                while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
            }
        }
    }

    private static void delete(File file) {
        if (file == null || !file.exists()) return;
        File[] children = file.listFiles();
        if (children != null) for (File child : children) delete(child);
        file.delete();
    }
}
