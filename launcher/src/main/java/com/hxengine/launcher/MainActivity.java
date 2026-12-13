package com.hxengine.launcher;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.Gravity;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;

/**
 * APK A: tiny launcher. It bundles APK B (the real Android editor) and asks
 * Android's PackageInstaller to install it. Projects live in this app's
 * private data and are exposed through ProjectProvider.
 */
public class MainActivity extends Activity {
    private static final String EDITOR_PACKAGE = "com.hxengine.editor";
    private static final int REQUEST_UNKNOWN_SOURCES = 1001;

    private TextView status;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setPadding(48, 32, 48, 32);
        layout.setBackgroundColor(Color.rgb(18, 21, 27));

        TextView title = new TextView(this);
        title.setText("HXEngine\nAndroid 编辑器启动器");
        title.setTextColor(Color.WHITE);
        title.setTextSize(26);
        title.setGravity(Gravity.CENTER);
        layout.addView(title);

        status = new TextView(this);
        status.setTextColor(Color.rgb(150, 205, 255));
        status.setTextSize(15);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, 24, 0, 24);
        layout.addView(status);

        Button install = new Button(this);
        install.setText("安装 / 启动内置编辑器");
        install.setAllCaps(false);
        install.setOnClickListener(v -> installOrLaunch());
        layout.addView(install, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        Button projects = new Button(this);
        projects.setText("创建启动器项目目录");
        projects.setAllCaps(false);
        projects.setOnClickListener(v -> {
            File dir = ProjectProvider.projectsDir(this);
            File demo = new File(dir, "demo");
            demo.mkdirs();
            Toast.makeText(this, "项目目录：" + dir.getAbsolutePath(), Toast.LENGTH_LONG).show();
            updateStatus();
        });
        layout.addView(projects, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        setContentView(layout);
        updateStatus();
    }

    @Override protected void onResume() {
        super.onResume();
        updateStatus();
    }

    private void updateStatus() {
        boolean installed = isEditorInstalled();
        status.setText(installed ? "编辑器已安装，可以直接启动。\n项目根目录：\n"
                + ProjectProvider.projectsDir(this).getAbsolutePath()
                : "编辑器尚未安装。点击下方按钮安装内置 APK 乙。\n项目根目录：\n"
                + ProjectProvider.projectsDir(this).getAbsolutePath());
    }

    private boolean isEditorInstalled() {
        try {
            getPackageManager().getPackageInfo(EDITOR_PACKAGE, 0);
            return true;
        } catch (PackageManager.NameNotFoundException ignored) {
            return false;
        }
    }

    private void installOrLaunch() {
        if (isEditorInstalled()) {
            launchEditor();
            return;
        }
        if (Build.VERSION.SDK_INT >= 26 && !getPackageManager().canRequestPackageInstalls()) {
            try {
                Intent intent = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        Uri.parse("package:" + getPackageName()));
                startActivityForResult(intent, REQUEST_UNKNOWN_SOURCES);
            } catch (Exception error) {
                Toast.makeText(this, "请允许安装未知来源应用", Toast.LENGTH_LONG).show();
            }
            return;
        }
        installEditor();
    }

    private void installEditor() {
        try {
            // The system installer is the most compatible path across Android
            // vendors. ApkProvider exposes the bundled APK as a content:// URI.
            Intent intent = new Intent(Intent.ACTION_VIEW);
            intent.setDataAndType(ApkProvider.EDITOR_APK, "application/vnd.android.package-archive");
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
            startActivity(intent);
            status.setText("已打开系统安装器，请确认安装内置编辑器。");
        } catch (Exception error) {
            status.setText("安装失败：" + error);
            Toast.makeText(this, "安装失败：" + error, Toast.LENGTH_LONG).show();
        }
    }

    private void launchEditor() {
        Intent intent = getPackageManager().getLaunchIntentForPackage(EDITOR_PACKAGE);
        if (intent == null) {
            Toast.makeText(this, "编辑器没有启动 Activity", Toast.LENGTH_LONG).show();
            return;
        }
        startActivity(intent);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_UNKNOWN_SOURCES) {
            if (Build.VERSION.SDK_INT >= 26 && getPackageManager().canRequestPackageInstalls()) installEditor();
            else Toast.makeText(this, "未授予安装权限", Toast.LENGTH_LONG).show();
        }
    }
}
