package com.hxengine.editor;

import android.content.Context;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/** Creates/locates the editor project inside app-private storage. */
public final class ProjectStore {
    private ProjectStore() {}

    public static File ensureDefaultProject(Context context) throws IOException {
        File projects = new File(context.getFilesDir(), "projects");
        File project = new File(projects, "demo");
        if (!new File(project, "main.hxproj").isFile()) {
            copyAssetTree(context, "default_project", project);
        }
        File launcherProject = LauncherProjects.importFromLauncher(context, project);
        if (launcherProject != project) {
            // Keep the editor's local working copy for native file access.
            copyTree(launcherProject, project);
        }
        // Make the launcher's /data/data/<launcher>/projects the canonical store.
        LauncherProjects.exportToLauncher(context, project, "demo");
        return project;
    }

    public static void syncBack(Context context, File project) {
        LauncherProjects.exportToLauncher(context, project, "demo");
    }

    private static void copyTree(File source, File target) throws IOException {
        File[] children = source.listFiles();
        if (children == null) return;
        if (!target.exists() && !target.mkdirs()) throw new IOException("mkdirs failed: " + target);
        for (File child : children) {
            File destination = new File(target, child.getName());
            if (child.isDirectory()) copyTree(child, destination);
            else {
                File parent = destination.getParentFile();
                if (parent != null) parent.mkdirs();
                try (InputStream in = new java.io.FileInputStream(child);
                     OutputStream out = new FileOutputStream(destination)) {
                    byte[] buffer = new byte[64 * 1024];
                    int read;
                    while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
                }
            }
        }
    }

    private static void copyAssetTree(Context context, String assetDir, File target) throws IOException {
        // AssetManager.list() cannot distinguish a file from a directory
        // reliably (it returns []/null for both on some Android versions).
        // Try a file open first; only create a directory when that fails.
        try (InputStream in = context.getAssets().open(assetDir)) {
            copy(in, target);
            return;
        } catch (IOException ignored) {
            // Not a file; continue as directory.
        }
        String[] children = context.getAssets().list(assetDir);
        if (children == null || children.length == 0) return;
        if (!target.exists() && !target.mkdirs()) throw new IOException("mkdirs failed: " + target);
        for (String child : children) {
            copyAssetTree(context, assetDir + "/" + child, new File(target, child));
        }
    }

    private static void copy(InputStream in, File target) throws IOException {
        File parent = target.getParentFile();
        if (parent != null && !parent.exists() && !parent.mkdirs()) throw new IOException("mkdirs failed");
        try (OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[64 * 1024];
            int read;
            while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
        }
    }
}
