package com.hxengine.editor;

import android.content.Context;
import android.os.Build;
import android.util.Log;

import org.apache.commons.compress.archivers.tar.TarArchiveEntry;
import org.apache.commons.compress.archivers.tar.TarArchiveInputStream;
import org.apache.commons.compress.compressors.gzip.GzipCompressorInputStream;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Downloads the self-hosted Android toolchain into /data/data/<editor>/files/toolchain.
 *
 * NOTE: official Android NDK and SDK build-tools are distributed as Linux
 * x86_64 host binaries. They are downloaded here for completeness, but cannot
 * be executed by an arm64 Android process. The built-in APK packager therefore
 * uses JDK 21 (aarch64) + apksigner.jar (platform-neutral Java) and a prebuilt
 * arm64 runtime template.
 */
public final class ToolchainManager {
    public interface Progress {
        void onProgress(String message, int percent);
        void onFinished(boolean success, String message);
    }

    public static final class Component {
        public final String id;
        public final String label;
        public final String url;
        public final String archive; // tar.gz | zip
        public final long approximateBytes;
        public final boolean hostExecutable;

        Component(String id, String label, String url, String archive, long approximateBytes,
                  boolean hostExecutable) {
            this.id = id;
            this.label = label;
            this.url = url;
            this.archive = archive;
            this.approximateBytes = approximateBytes;
            this.hostExecutable = hostExecutable;
        }
    }

    private static final String TAG = "HXToolchain";
    private final Context context;
    private final File root;
    private final File downloads;

    public static final List<Component> COMPONENTS = new ArrayList<>();

    static {
        COMPONENTS.add(new Component("jdk",
                "JDK 21 (Temurin, Linux aarch64)",
                "https://github.com/adoptium/temurin21-binaries/releases/download/jdk-21.0.5%2B11/OpenJDK21U-jdk_aarch64_linux_hotspot_21.0.5_11.tar.gz",
                "tar.gz", 190L * 1024 * 1024, true));
        COMPONENTS.add(new Component("gradle",
                "Gradle 8.7",
                "https://services.gradle.org/distributions/gradle-8.7-bin.zip",
                "zip", 130L * 1024 * 1024, true));
        COMPONENTS.add(new Component("cmake",
                "CMake 3.29.6 (Linux aarch64)",
                "https://github.com/Kitware/CMake/releases/download/v3.29.6/cmake-3.29.6-linux-aarch64.tar.gz",
                "tar.gz", 70L * 1024 * 1024, true));
        COMPONENTS.add(new Component("sdk-platform",
                "Android SDK Platform 34（资源文件）",
                "https://dl.google.com/android/repository/platform-34_r03.zip",
                "zip", 65L * 1024 * 1024, false));
        COMPONENTS.add(new Component("apksigner",
                "apksigner（Java，平台无关）",
                "https://github.com/patrickfav/uber-apk-signer/releases/download/v1.3.0/uber-apk-signer-1.3.0.jar",
                "jar", 3L * 1024 * 1024, true));
    }

    public ToolchainManager(Context context) {
        this.context = context.getApplicationContext();
        this.root = new File(this.context.getFilesDir(), "toolchain");
        this.downloads = new File(this.context.getCacheDir(), "toolchain-downloads");
        if (!root.exists()) root.mkdirs();
        if (!downloads.exists()) downloads.mkdirs();
    }

    public File root() { return root; }
    public File componentDir(String id) { return new File(root, id); }
    public boolean isInstalled(String id) {
        return new File(componentDir(id), ".installed").isFile();
    }

    public File apksignerJar() {
        File jar = new File(root, "apksigner/uber-apk-signer.jar");
        return jar.isFile() ? jar : null;
    }

    public File javaExecutable() {
        File java = new File(root, "jdk/bin/java");
        if (java.isFile()) return java;
        File home = new File(System.getProperty("java.home", ""));
        java = new File(home, "bin/java");
        return java.isFile() ? java : null;
    }

    public File keytoolExecutable() {
        File keytool = new File(root, "jdk/bin/keytool");
        if (keytool.isFile()) return keytool;
        File home = new File(System.getProperty("java.home", ""));
        keytool = new File(home, "bin/keytool");
        return keytool.isFile() ? keytool : null;
    }

    public String hostWarning() {
        return "所有编辑器与运行时组件均为 ARM64-v8a；不下载/不打包 x86_64。"
                + "官方 NDK/Build-Tools 主机程序是 x86_64，因此不纳入自举组件；"
                + "内置打包器使用 arm64 运行时模板 + JDK 21 aarch64 + 平台无关 apksigner。";
    }

    public void downloadAll(Progress progress) {
        new Thread(() -> {
            try {
                int count = COMPONENTS.size();
                for (int i = 0; i < count; i++) {
                    Component component = COMPONENTS.get(i);
                    if (progress != null) {
                        progress.onProgress("检查 " + component.label, i * 100 / count);
                    }
                    if (isInstalled(component.id)) continue;
                    install(component, progress, i, count);
                }
                if (progress != null) progress.onFinished(true, "组件安装完成");
            } catch (Exception error) {
                Log.e(TAG, "toolchain failed", error);
                if (progress != null) progress.onFinished(false, error.getMessage());
            }
        }, "HXToolchainDownload").start();
    }

    private void install(Component component, Progress progress, int index, int count) throws IOException {
        File archive = new File(downloads, component.id + "." + component.archive.replace("tar.gz", "tar.gz"));
        if (!archive.isFile() || archive.length() < 1024) {
            download(component.url, archive, component.label, progress, index, count);
        }
        if (progress != null) progress.onProgress("解压 " + component.label, (index * 100 + 60) / count);
        File destination = componentDir(component.id);
        deleteTree(destination);
        if (!destination.mkdirs()) throw new IOException("无法创建 " + destination);
        if ("tar.gz".equals(component.archive)) {
            extractTarGz(archive, destination);
        } else if ("jar".equals(component.archive)) {
            File jar = new File(destination, "uber-apk-signer.jar");
            copyFile(archive, jar);
        } else {
            extractZip(archive, destination);
        }
        File marker = new File(destination, ".installed");
        try (FileOutputStream out = new FileOutputStream(marker)) {
            out.write((component.url + "\n").getBytes("UTF-8"));
        }
        if (!component.hostExecutable) {
            File note = new File(destination, "HOST_ARCH_NOTICE.txt");
            try (FileOutputStream out = new FileOutputStream(note)) {
                out.write(("此官方包是 Linux x86_64 主机程序，arm64 Android 不能直接执行。\n"
                        + "编辑器内置打包器不依赖这些二进制。\n").getBytes("UTF-8"));
            }
        }
    }

    private void download(String address, File target, String label, Progress progress, int index, int count)
            throws IOException {
        HttpURLConnection connection = null;
        for (int redirect = 0; redirect < 6; redirect++) {
            connection = (HttpURLConnection) new URL(address).openConnection();
            connection.setInstanceFollowRedirects(false);
            connection.setConnectTimeout(20000);
            connection.setReadTimeout(30000);
            connection.setRequestProperty("User-Agent", "HXEngine-Android-Editor");
            int code = connection.getResponseCode();
            if (code >= 300 && code < 400) {
                String location = connection.getHeaderField("Location");
                connection.disconnect();
                if (location == null) throw new IOException("HTTP " + code + " 无跳转地址");
                address = location;
                continue;
            }
            if (code != 200) throw new IOException("HTTP " + code + " " + address);
            break;
        }
        if (connection == null) throw new IOException("下载失败");
        long total = connection.getContentLengthLong();
        try (InputStream in = new BufferedInputStream(connection.getInputStream());
             OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[128 * 1024];
            long done = 0;
            int read;
            int lastPercent = -1;
            while ((read = in.read(buffer)) > 0) {
                out.write(buffer, 0, read);
                done += read;
                if (total > 0 && progress != null) {
                    int percent = (int) (done * 100 / total);
                    if (percent != lastPercent) {
                        lastPercent = percent;
                        progress.onProgress("下载 " + label + " " + percent + "%", (index * 100 + percent * 60 / 100) / count);
                    }
                }
            }
        } finally {
            connection.disconnect();
        }
        if (total > 0 && target.length() != total) throw new IOException("下载不完整：" + target.length() + "/" + total);
    }

    private static void extractZip(File archive, File destination) throws IOException {
        byte[] buffer = new byte[128 * 1024];
        try (ZipInputStream zip = new ZipInputStream(new FileInputStream(archive))) {
            ZipEntry entry;
            while ((entry = zip.getNextEntry()) != null) {
                File target = safeChild(destination, stripRoot(entry.getName()));
                if (entry.isDirectory()) {
                    target.mkdirs();
                    continue;
                }
                File parent = target.getParentFile();
                if (parent != null) parent.mkdirs();
                try (OutputStream out = new FileOutputStream(target)) {
                    int read;
                    while ((read = zip.read(buffer)) > 0) out.write(buffer, 0, read);
                }
                zip.closeEntry();
            }
        }
    }

    private static void extractTarGz(File archive, File destination) throws IOException {
        byte[] buffer = new byte[128 * 1024];
        try (TarArchiveInputStream tar = new TarArchiveInputStream(
                new GzipCompressorInputStream(new BufferedInputStream(new FileInputStream(archive))))) {
            TarArchiveEntry entry;
            while ((entry = tar.getNextTarEntry()) != null) {
                String name = stripRoot(entry.getName());
                if (name.isEmpty()) continue;
                File target = safeChild(destination, name);
                if (entry.isDirectory()) {
                    target.mkdirs();
                    continue;
                }
                File parent = target.getParentFile();
                if (parent != null) parent.mkdirs();
                try (OutputStream out = new FileOutputStream(target)) {
                    int read;
                    while ((read = tar.read(buffer)) > 0) out.write(buffer, 0, read);
                }
            }
        }
    }

    /** Repositories wrap archives in one top-level directory; strip it. */
    private static String stripRoot(String name) {
        String normalized = name.replace('\\', '/');
        int slash = normalized.indexOf('/');
        return slash >= 0 ? normalized.substring(slash + 1) : normalized;
    }

    private static File safeChild(File parent, String name) throws IOException {
        File target = new File(parent, name);
        String canonicalParent = parent.getCanonicalPath() + File.separator;
        String canonicalTarget = target.getCanonicalPath();
        if (!canonicalTarget.startsWith(canonicalParent)) throw new IOException("非法解压路径：" + name);
        return target;
    }

    private static void deleteTree(File file) {
        if (file == null || !file.exists()) return;
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        file.delete();
    }

    private static void copyFile(File source, File target) throws IOException {
        File parent = target.getParentFile();
        if (parent != null) parent.mkdirs();
        try (InputStream in = new FileInputStream(source); OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[128 * 1024];
            int read;
            while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
        }
    }
}
