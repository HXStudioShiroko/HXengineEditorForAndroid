package com.hxengine.editor;

import android.content.Context;
import android.os.Environment;
import android.util.Log;

import com.android.apksig.ApkSigner;

import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FilterOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.security.PrivateKey;
import java.security.cert.Certificate;
import java.security.cert.X509Certificate;
import java.util.Collections;
import java.util.Enumeration;
import java.util.HashSet;
import java.util.Set;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/**
 * Builds a standalone arm64 APK from the current project.
 *
 * The Android editor ships a prebuilt arm64 runtime template. This packager
 * replaces the template's asset tree with the user's project, strips x86_64
 * native libraries, then signs with the downloaded JDK + apksigner.jar. This
 * avoids executing x86_64-only Android SDK host tools on an arm64 device.
 */
public final class ApkBuilder {
    public interface Progress {
        void onProgress(String message, int percent);
        void onFinished(boolean success, String message, File output);
    }

    private static final String TAG = "HXApkBuilder";
    private final Context context;
    private final ToolchainManager toolchain;

    public ApkBuilder(Context context) {
        this.context = context.getApplicationContext();
        this.toolchain = new ToolchainManager(context);
    }

    public File outputDirectory() {
        File external = new File(Environment.getExternalStorageDirectory(), "HXEngine");
        if (!external.exists()) external.mkdirs();
        if (external.isDirectory() && external.canWrite()) return external;
        File fallback = new File(context.getExternalFilesDir(null), "HXEngine");
        if (!fallback.exists()) fallback.mkdirs();
        return fallback;
    }

    public void build(File projectDir, Progress progress) {
        new Thread(() -> {
            File output = null;
            try {
                if (progress != null) progress.onProgress("读取 arm64 运行时模板", 2);
                File template = copyAssetToCache("runtime-template.apk");
                File raw = new File(context.getCacheDir(), "hxengine-unsigned.apk");
                if (raw.exists()) raw.delete();

                Set<String> assets = collectProjectAssets(projectDir);
                int total = assets.size() + 20;
                int done = 0;
                try (ZipFile zip = new ZipFile(template);
                     CountingOutputStream counting = new CountingOutputStream(new FileOutputStream(raw));
                     ZipOutputStream out = new ZipOutputStream(counting)) {
                    Enumeration<? extends ZipEntry> entries = zip.entries();
                    while (entries.hasMoreElements()) {
                        ZipEntry entry = entries.nextElement();
                        String name = entry.getName();
                        if (name.startsWith("META-INF/")) continue;
                        if (name.startsWith("assets/")) continue;
                        if (name.startsWith("lib/x86_64/")) continue;
                        if (name.startsWith("lib/x86/")) continue;
                        if (name.equals("stamp-cert-sha256")) continue;
                        ZipEntry copy = new ZipEntry(name);
                        copy.setTime(entry.getTime());
                        int alignment = 1;
                        if (name.equals("resources.arsc")) {
                            alignment = 4;
                            copy.setMethod(ZipEntry.STORED);
                            copy.setSize(entry.getSize());
                            copy.setCompressedSize(entry.getSize());
                            copy.setCrc(entry.getCrc());
                        } else if (name.startsWith("lib/")) {
                            alignment = 4096;
                            copy.setMethod(ZipEntry.STORED);
                            copy.setSize(entry.getSize());
                            copy.setCompressedSize(entry.getSize());
                            copy.setCrc(entry.getCrc());
                        }
                        alignEntry(counting, copy, alignment);
                        out.putNextEntry(copy);
                        if (!entry.isDirectory()) {
                            try (InputStream in = zip.getInputStream(entry)) {
                                copy(in, out);
                            }
                        }
                        out.closeEntry();
                        done++;
                        if (progress != null && (done % 8) == 0) {
                            progress.onProgress("复制运行时 " + name, Math.min(85, 5 + done * 70 / Math.max(1, total)));
                        }
                    }
                    for (String asset : assets) {
                        File file = new File(projectDir, asset);
                        ZipEntry entry = new ZipEntry("assets/" + asset.replace('\\', '/'));
                        entry.setTime(file.lastModified());
                        out.putNextEntry(entry);
                        try (InputStream in = new BufferedInputStream(new FileInputStream(file))) {
                            copy(in, out);
                        }
                        out.closeEntry();
                        done++;
                        if (progress != null) {
                            progress.onProgress("打包资源 " + asset, Math.min(90, 5 + done * 80 / Math.max(1, total)));
                        }
                    }
                }

                if (progress != null) progress.onProgress("签名 APK", 92);
                File signed = new File(outputDirectory(), sanitize(projectDir.getName()) + "-arm64.apk");
                if (signed.exists()) signed.delete();
                String signMessage = sign(raw, signed);
                if (signed.isFile() && signed.length() > 0) {
                    output = signed;
                    if (progress != null) progress.onFinished(true, signMessage, output);
                } else {
                    File unsigned = new File(outputDirectory(), sanitize(projectDir.getName()) + "-arm64-unsigned.apk");
                    copyFile(raw, unsigned);
                    output = unsigned;
                    if (progress != null) progress.onFinished(false, signMessage, output);
                }
            } catch (Exception error) {
                Log.e(TAG, "build failed", error);
                if (progress != null) progress.onFinished(false, error.toString(), output);
            }
        }, "HXApkBuilder").start();
    }

    /** Files that belong in the runtime APK's assets/ directory. */
    private Set<String> collectProjectAssets(File project) {
        Set<String> result = new HashSet<>();
        collect(project, project, result);
        return result;
    }

    private void collect(File root, File current, Set<String> out) {
        File[] children = current.listFiles();
        if (children == null) return;
        for (File child : children) {
            String name = child.getName();
            if (name.equals("Build") || name.equals("Dist") || name.equals(".git")) continue;
            if (child.isDirectory()) {
                collect(root, child, out);
            } else {
                String relative = root.toURI().relativize(child.toURI()).getPath();
                if (relative.startsWith("assets/")) relative = relative.substring("assets/".length());
                out.add(relative);
            }
        }
    }

    private File copyAssetToCache(String name) throws IOException {
        File target = new File(context.getCacheDir(), name);
        try (InputStream in = context.getAssets().open(name);
             OutputStream out = new FileOutputStream(target)) {
            copy(in, out);
        }
        return target;
    }

    private String sign(File raw, File signed) {
        try {
            if (signWithApksig(raw, signed)) {
                return "已生成 arm64 APK：" + signed.getAbsolutePath();
            }
        } catch (Exception error) {
            Log.w(TAG, "in-process apksig failed", error);
        }
        try {
            File apksigner = findApksigner();
            File java = toolchain.javaExecutable();
            if (apksigner == null || java == null) {
                return "未找到 JDK/apksigner，已输出未签名 APK（需要安装组件后才能安装）";
            }
            File keystore = new File(context.getFilesDir(), "hxengine-debug.keystore");
            if (!keystore.isFile()) {
                File keytool = toolchain.keytoolExecutable();
                if (keytool != null) {
                    runTool(keytool, "-genkeypair", "-noprompt", "-alias", "hxengine",
                            "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
                            "-storepass", "android", "-keypass", "android",
                            "-keystore", keystore.getAbsolutePath(),
                            "-dname", "CN=HXEngine, OU=Editor, O=HX Studio, C=CN");
                }
            }
            if (!keystore.isFile()) return "无法创建签名密钥";
            String result;
            if (apksigner.getName().startsWith("uber-apk-signer")) {
                File outDir = signed.getParentFile();
                result = run(java, "-jar", apksigner.getAbsolutePath(),
                        "--apks", raw.getAbsolutePath(),
                        "--ks", keystore.getAbsolutePath(),
                        "--ksAlias", "hxengine",
                        "--ksPass", "android",
                        "--ksKeyPass", "android",
                        "--out", outDir.getAbsolutePath(),
                        "--allowResign", "--overwrite");
                File generated = newestSigned(outDir);
                if (generated != null) copyFile(generated, signed);
            } else {
                result = run(java, "-jar", apksigner.getAbsolutePath(), "sign",
                        "--ks", keystore.getAbsolutePath(), "--ks-pass", "pass:android",
                        "--key-pass", "pass:android", "--min-sdk-version", "26",
                        "--out", signed.getAbsolutePath(), raw.getAbsolutePath());
            }
            if (signed.isFile() && signed.length() > 0) {
                return "已生成 arm64 APK：" + signed.getAbsolutePath();
            }
            return "apksigner 返回：" + result;
        } catch (Exception error) {
            return "签名失败：" + error;
        }
    }

    private boolean signWithApksig(File raw, File signed) throws Exception {
        try (InputStream in = context.getAssets().open("hxengine-debug.p12")) {
            KeyStore keyStore = KeyStore.getInstance("PKCS12");
            keyStore.load(in, "android".toCharArray());
            String alias = null;
            Enumeration<String> aliases = keyStore.aliases();
            while (aliases.hasMoreElements()) {
                String candidate = aliases.nextElement();
                if (keyStore.isKeyEntry(candidate)) { alias = candidate; break; }
            }
            if (alias == null) return false;
            PrivateKey key = (PrivateKey) keyStore.getKey(alias, "android".toCharArray());
            Certificate certificate = keyStore.getCertificate(alias);
            if (key == null || certificate == null) return false;
            ApkSigner.SignerConfig signerConfig = new ApkSigner.SignerConfig.Builder(
                    "HXEngine", key, Collections.singletonList((X509Certificate) certificate)).build();
            ApkSigner signer = new ApkSigner.Builder(Collections.singletonList(signerConfig))
                    .setInputApk(raw)
                    .setOutputApk(signed)
                    .setV1SigningEnabled(true)
                    .setV2SigningEnabled(true)
                    .build();
            signer.sign();
            return signed.isFile() && signed.length() > 0;
        }
    }

    private File findApksigner() {
        File jar = toolchain.apksignerJar();
        if (jar != null && jar.isFile()) return jar;
        File root = toolchain.root();
        return find(root, "uber-apk-signer.jar", 0);
    }

    private File newestSigned(File directory) {
        File[] files = directory.listFiles();
        if (files == null) return null;
        File best = null;
        for (File file : files) {
            if (!file.isFile() || !file.getName().endsWith(".apk")) continue;
            if (!file.getName().contains("signed")) continue;
            if (best == null || file.lastModified() > best.lastModified()) best = file;
        }
        return best;
    }

    private File find(File directory, String name, int depth) {
        if (directory == null || depth > 7) return null;
        File[] children = directory.listFiles();
        if (children == null) return null;
        for (File child : children) {
            if (child.isFile() && child.getName().equals(name)) return child;
            if (child.isDirectory()) {
                File found = find(child, name, depth + 1);
                if (found != null) return found;
            }
        }
        return null;
    }

    private static String run(File java, String... args) throws IOException, InterruptedException {
        java.util.List<String> command = new java.util.ArrayList<>();
        command.add(java.getAbsolutePath());
        for (String arg : args) command.add(arg);
        return runCommand(command);
    }

    private static String runTool(File executable, String... args) throws IOException, InterruptedException {
        java.util.List<String> command = new java.util.ArrayList<>();
        command.add(executable.getAbsolutePath());
        for (String arg : args) command.add(arg);
        return runCommand(command);
    }

    private static String runCommand(java.util.List<String> command) throws IOException, InterruptedException {
        ProcessBuilder builder = new ProcessBuilder(command);
        builder.redirectErrorStream(true);
        Process process = builder.start();
        StringBuilder output = new StringBuilder();
        try (InputStream in = process.getInputStream()) {
            byte[] buffer = new byte[4096];
            int read;
            while ((read = in.read(buffer)) > 0) output.append(new String(buffer, 0, read));
        }
        process.waitFor();
        return output.toString();
    }

    private static void alignEntry(CountingOutputStream counting, ZipEntry entry, int alignment) {
        if (alignment <= 1) return;
        int nameLength = entry.getName().getBytes(StandardCharsets.UTF_8).length;
        long header = 30L + nameLength;
        int padding = (int) ((alignment - ((counting.count + header) % alignment)) % alignment);
        if (padding > 0) {
            entry.setExtra(new byte[padding]);
        }
    }

    private static final class CountingOutputStream extends FilterOutputStream {
        long count;
        CountingOutputStream(OutputStream out) { super(out); }
        @Override public void write(int b) throws IOException { out.write(b); count++; }
        @Override public void write(byte[] b, int off, int len) throws IOException {
            out.write(b, off, len);
            count += len;
        }
    }

    private static void copyFile(File source, File target) throws IOException {
        try (InputStream in = new FileInputStream(source); OutputStream out = new FileOutputStream(target)) {
            copy(in, out);
        }
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buffer = new byte[128 * 1024];
        int read;
        while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
    }

    private static String sanitize(String name) {
        return name.replaceAll("[^A-Za-z0-9._-]", "_");
    }
}
