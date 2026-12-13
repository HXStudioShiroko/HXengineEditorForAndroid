package com.hxengine.editor;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.BaseAdapter;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Locale;

/**
 * In-app GUI file manager used by the import button. It avoids Android's
 * document picker so the editor keeps a desktop-like file panel and can browse
 * the project, app-private storage and shared storage.
 */
public class FileBrowserActivity extends Activity {
    public static final String EXTRA_START = "start";
    public static final String EXTRA_PROJECT = "project";
    public static final String EXTRA_PATH = "path";

    private File current;
    private LinearLayout crumbs;
    private ListView list;
    private FileAdapter adapter;
    private File start;
    private File projectRoot;
    private boolean pendingInternal;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(Color.rgb(18, 21, 27));
        String path = getIntent().getStringExtra(EXTRA_START);
        if (path == null) path = Environment.getExternalStorageDirectory().getAbsolutePath();
        start = new File(path);
        String project = getIntent().getStringExtra(EXTRA_PROJECT);
        projectRoot = project == null ? start : new File(project);
        current = start.isDirectory() ? start : start.getParentFile();
        if (current == null) current = Environment.getExternalStorageDirectory();

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.rgb(24, 27, 34));

        LinearLayout top = new LinearLayout(this);
        top.setOrientation(LinearLayout.HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);
        top.setPadding(dp(8), dp(6), dp(8), dp(6));
        top.setBackgroundColor(Color.rgb(42, 47, 59));
        top.addView(button("← 上级", v -> goUp()));
        top.addView(button("项目", v -> open(projectRoot)));
        top.addView(button("应用私有", v -> open(getFilesDir())));
        top.addView(button("外部私有", v -> open(getExternalFilesDir(null))));
        top.addView(button("内部存储", v -> openInternal()));
        top.addView(button("取消", v -> finish()));
        root.addView(top);

        crumbs = new LinearLayout(this);
        crumbs.setOrientation(LinearLayout.HORIZONTAL);
        crumbs.setPadding(dp(8), dp(4), dp(8), dp(4));
        root.addView(crumbs);

        list = new ListView(this);
        list.setBackgroundColor(Color.rgb(24, 27, 34));
        list.setDivider(null);
        adapter = new FileAdapter();
        list.setAdapter(adapter);
        list.setOnItemClickListener((parent, view, position, id) -> {
            File file = adapter.items.get(position);
            if (file.isDirectory()) open(file);
            else {
                Intent result = new Intent();
                result.putExtra(EXTRA_PATH, file.getAbsolutePath());
                setResult(RESULT_OK, result);
                finish();
            }
        });
        root.addView(list, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);
        open(current);
    }

    private void goUp() {
        File parent = current.getParentFile();
        if (parent != null) open(parent);
    }

    private void openInternal() {
        if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
            pendingInternal = true;
            Toast.makeText(this, "需要“所有文件访问权限”才能浏览内部存储", Toast.LENGTH_LONG).show();
            try {
                Intent intent = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName()));
                startActivity(intent);
            } catch (Exception ignored) {
                open(Environment.getExternalStorageDirectory());
            }
            return;
        }
        open(Environment.getExternalStorageDirectory());
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (pendingInternal && (Build.VERSION.SDK_INT < 30 || Environment.isExternalStorageManager())) {
            pendingInternal = false;
            open(Environment.getExternalStorageDirectory());
        }
    }

    private void open(File directory) {
        if (directory == null || !directory.isDirectory()) return;
        current = directory;
        File[] files = directory.listFiles();
        List<File> items = new ArrayList<>();
        if (files != null) items.addAll(Arrays.asList(files));
        Collections.sort(items, (a, b) -> {
            if (a.isDirectory() != b.isDirectory()) return a.isDirectory() ? -1 : 1;
            return a.getName().compareToIgnoreCase(b.getName());
        });
        adapter.items = items;
        adapter.notifyDataSetChanged();
        crumbs.removeAllViews();
        crumbs.addView(pathText(current.getAbsolutePath()));
    }

    private TextView pathText(String path) {
        TextView view = new TextView(this);
        view.setText(path);
        view.setTextColor(Color.rgb(240, 166, 90));
        view.setTextSize(10);
        view.setTypeface(Typeface.MONOSPACE);
        return view;
    }

    private Button button(String text, View.OnClickListener action) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(10);
        button.setTextColor(Color.rgb(228, 232, 240));
        button.setBackgroundColor(Color.rgb(55, 61, 75));
        button.setPadding(dp(6), 0, dp(6), 0);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setOnClickListener(action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(32));
        params.setMargins(dp(2), 0, dp(2), 0);
        button.setLayoutParams(params);
        return button;
    }

    private final class FileAdapter extends BaseAdapter {
        List<File> items = new ArrayList<>();

        @Override public int getCount() { return items.size(); }
        @Override public Object getItem(int position) { return items.get(position); }
        @Override public long getItemId(int position) { return position; }

        @Override
        public View getView(int position, View convertView, ViewGroup parent) {
            LinearLayout row = new LinearLayout(FileBrowserActivity.this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            row.setPadding(dp(12), dp(8), dp(12), dp(8));
            File file = items.get(position);
            TextView name = new TextView(FileBrowserActivity.this);
            name.setText((file.isDirectory() ? "📁  " : "📄  ") + file.getName());
            name.setTextColor(file.isDirectory() ? Color.rgb(240, 166, 90) : Color.rgb(228, 232, 240));
            name.setTextSize(12);
            row.addView(name, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            TextView size = new TextView(FileBrowserActivity.this);
            size.setText(file.isDirectory() ? "" : human(file.length()));
            size.setTextColor(Color.rgb(148, 160, 178));
            size.setTextSize(9);
            row.addView(size);
            return row;
        }
    }

    private static String human(long bytes) {
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1024 * 1024) return String.format(Locale.US, "%.1f KB", bytes / 1024.0);
        return String.format(Locale.US, "%.1f MB", bytes / (1024.0 * 1024.0));
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    @Override public void onBackPressed() {
        File parent = current.getParentFile();
        if (parent != null && !current.equals(start)) {
            open(parent);
        } else {
            super.onBackPressed();
        }
    }
}
