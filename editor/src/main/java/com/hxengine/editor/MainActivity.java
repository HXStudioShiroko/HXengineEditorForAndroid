package com.hxengine.editor;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.text.InputType;
import android.util.TypedValue;
import android.view.GestureDetector;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.File;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Android editor shell laid out like the desktop HXEditor:
 *
 *   [ hierarchy ] [ viewport + toolbar + console ] [ inspector ]
 *
 * The viewport is native Vulkan; all touch-first chrome is Android Views.
 */
public class MainActivity extends Activity implements EditorSurface.Listener {
    private static final int BG = Color.rgb(24, 27, 34);
    private static final int PANEL = Color.rgb(31, 35, 44);
    private static final int HEADER = Color.rgb(42, 47, 59);
    private static final int TEXT = Color.rgb(228, 232, 240);
    private static final int MUTED = Color.rgb(148, 160, 178);
    private static final int ACCENT = Color.rgb(240, 166, 90);
    private static final int REQUEST_IMPORT = 2001;
    private static final int REQUEST_CUTSCENE_VIDEO = 2002;

    private LinearLayout root;
    private EditorSurface surface;
    private LinearLayout hierarchyList;
    private LinearLayout inspectorBody;
    private LinearLayout assetList;
    private LinearLayout animationList;
    private LinearLayout cutsceneList;
    private int selectedAnimation = -1;
    private int selectedCutscene = -1;
    private String cutsceneSignature = "";
    private TextView consoleText;
    private TextView statusText;
    private TextView selectionText;
    private TextView sceneLabel;
    private EditText nameField;
    private EditText posX, posY, posZ, rotX, rotY, rotZ, scaleX, scaleY, scaleZ;
    private EditText layerField, lightXField, lightYField, lightZField, ambientField, gridField;
    private EditText animationTimeField, cutsceneTimeField;
    private CheckBox collisionBox, physicsBox, scene2DBox, gravityBox, cameraPhysicsBox;
    private String nativeLog = "";
    private final List<String> sceneNames = new ArrayList<>();
    private int sceneIndex = 0;
    private File projectDir;
    private int dragMode = 0;
    private int selected = -1;
    private boolean dragging = false;
    private boolean sculpting = false;
    private int brushMode = 0;
    private float brushRadius = 3.0f;
    private float brushStrength = 1.0f;
    private GestureDetector gestures;
    private ScaleGestureDetector scaleGestures;
    private String hierarchySignature = "";
    private String animationSignature = "";
    private String console = "";
    private final SimpleDateFormat clock = new SimpleDateFormat("HH:mm:ss", Locale.US);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        enterFullscreen();
        try {
            projectDir = ProjectStore.ensureDefaultProject(this);
        } catch (Exception error) {
            Toast.makeText(this, "项目初始化失败：" + error.getMessage(), Toast.LENGTH_LONG).show();
            finish();
            return;
        }

        root = new LinearLayout(this);
        root.setOrientation(LinearLayout.HORIZONTAL);
        root.setBackgroundColor(BG);

        root.addView(buildHierarchy(), new LinearLayout.LayoutParams(
                dp(230), ViewGroup.LayoutParams.MATCH_PARENT));

        LinearLayout center = new LinearLayout(this);
        center.setOrientation(LinearLayout.VERTICAL);
        center.setBackgroundColor(BG);
        center.addView(buildToolbar(), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(44)));
        surface = new EditorSurface(this, projectDir.getAbsolutePath(), this);
        center.addView(surface, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        center.addView(buildConsole(), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(128)));
        root.addView(center, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f));

        root.addView(buildInspector(), new LinearLayout.LayoutParams(
                dp(300), ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(root);
        installGestures();
        refreshAssets();

        surface.postDelayed(new Runnable() {
            @Override public void run() {
                refreshInfo();
                surface.postDelayed(this, 400);
            }
        }, 400);
    }

    private View buildHierarchy() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(PANEL);
        panel.addView(header("层级"), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(40)));

        LinearLayout sceneRow = new LinearLayout(this);
        sceneRow.setOrientation(LinearLayout.HORIZONTAL);
        sceneRow.setGravity(Gravity.CENTER_VERTICAL);
        sceneRow.setBackgroundColor(Color.rgb(38, 43, 54));
        sceneLabel = new TextView(this);
        sceneLabel.setText("场景");
        sceneLabel.setTextColor(ACCENT);
        sceneLabel.setTextSize(10);
        sceneLabel.setPadding(dp(8), 0, dp(4), 0);
        sceneRow.addView(sceneLabel, new LinearLayout.LayoutParams(0, dp(32), 1f));
        sceneRow.addView(smallButton("+", v -> newScene()));
        sceneRow.addView(smallButton("✎", v -> renameScene()));
        sceneRow.addView(smallButton("⇄", v -> switchScene()));
        sceneRow.addView(smallButton("×", v -> deleteScene()));
        panel.addView(sceneRow);

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setPadding(dp(6), dp(4), dp(6), dp(4));
        actions.addView(smallButton("+ 方块", v -> addCube()));
        actions.addView(smallButton("+ 地形", v -> showTerrainDialog()));
        panel.addView(actions);

        ScrollView scroll = new ScrollView(this);
        hierarchyList = new LinearLayout(this);
        hierarchyList.setOrientation(LinearLayout.VERTICAL);
        hierarchyList.setPadding(dp(4), dp(4), dp(4), dp(4));
        scroll.addView(hierarchyList);
        panel.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        TextView hint = new TextView(this);
        hint.setText("点击选中\n长按视口中的对象后拖动");
        hint.setTextColor(MUTED);
        hint.setTextSize(10);
        hint.setPadding(dp(8), dp(4), dp(8), dp(8));
        panel.addView(hint);
        return panel;
    }

    private View buildToolbar() {
        HorizontalScrollView scroll = new HorizontalScrollView(this);
        scroll.setBackgroundColor(HEADER);
        scroll.setHorizontalScrollBarEnabled(false);
        LinearLayout bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(6), 0, dp(6), 0);
        bar.addView(smallButton("保存", v -> {
            if (surface != null) surface.save();
            ProjectStore.syncBack(this, projectDir);
            log("场景已保存");
        }));
        bar.addView(smallButton("项目", v -> showProjectSettings()));
        bar.addView(smallButton("Shader", v -> editShaderSource()));
        bar.addView(smallButton("构建 APK", v -> buildApk()));
        bar.addView(smallButton("组件", v -> showToolchainDialog()));
        bar.addView(smallButton("导入", v -> openImportBrowser()));
        bar.addView(smallButton("使用说明", v -> showHelp()));
        bar.addView(smallButton("重置视角", v -> resetCamera()));
        bar.addView(smallButton("移动", v -> { dragMode = 0; log("拖动模式：移动"); }));
        bar.addView(smallButton("高度", v -> { dragMode = 1; log("拖动模式：高度"); }));
        bar.addView(smallButton("旋转", v -> { dragMode = 2; log("拖动模式：旋转"); }));
        bar.addView(smallButton("抬笔", v -> { dragMode = 3; brushMode = 0; log("地形：抬高笔刷"); }));
        bar.addView(smallButton("压笔", v -> { dragMode = 3; brushMode = 1; log("地形：压低笔刷"); }));
        bar.addView(smallButton("平滑", v -> { dragMode = 3; brushMode = 2; log("地形：平滑笔刷"); }));
        scroll.addView(bar);
        return scroll;
    }

    private View buildConsole() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(PANEL);
        panel.addView(header("控制台"), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(32)));
        ScrollView scroll = new ScrollView(this);
        consoleText = new TextView(this);
        consoleText.setTextColor(Color.rgb(185, 225, 185));
        consoleText.setTypeface(Typeface.MONOSPACE);
        consoleText.setTextSize(10);
        consoleText.setPadding(dp(8), dp(4), dp(8), dp(4));
        consoleText.setText("HXEngine 编辑器控制台\n");
        scroll.addView(consoleText);
        panel.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return panel;
    }

    private View buildInspector() {
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setBackgroundColor(PANEL);
        panel.addView(header("检查器"), new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(40)));

        ScrollView scroll = new ScrollView(this);
        inspectorBody = new LinearLayout(this);
        inspectorBody.setOrientation(LinearLayout.VERTICAL);
        inspectorBody.setPadding(dp(10), dp(6), dp(10), dp(10));

        statusText = new TextView(this);
        statusText.setTextColor(ACCENT);
        statusText.setTextSize(11);
        statusText.setText("点击视口选择对象");
        inspectorBody.addView(statusText);

        selectionText = new TextView(this);
        selectionText.setTextColor(TEXT);
        selectionText.setTextSize(11);
        selectionText.setPadding(0, dp(4), 0, dp(8));
        selectionText.setText("未选中对象");
        inspectorBody.addView(selectionText);

        inspectorBody.addView(section("变换"));
        nameField = numberField("方块");
        nameField.setInputType(InputType.TYPE_CLASS_TEXT);
        inspectorBody.addView(tinyLabel("名称"));
        inspectorBody.addView(nameField);
        posX = numberField("0"); posY = numberField("0"); posZ = numberField("0");
        rotX = numberField("0"); rotY = numberField("0"); rotZ = numberField("0");
        scaleX = numberField("1"); scaleY = numberField("1"); scaleZ = numberField("1");
        inspectorBody.addView(vecRow("位置 X", posX, "Y", posY, "Z", posZ));
        inspectorBody.addView(vecRow("旋转 X", rotX, "Y", rotY, "Z", rotZ));
        inspectorBody.addView(vecRow("缩放 X", scaleX, "Y", scaleY, "Z", scaleZ));
        layerField = numberField("0");
        inspectorBody.addView(tinyLabel("2D Layer（越小越靠后）"));
        inspectorBody.addView(layerField);
        collisionBox = new CheckBox(this);
        collisionBox.setText("碰撞箱");
        collisionBox.setTextColor(TEXT);
        collisionBox.setTextSize(10);
        inspectorBody.addView(collisionBox);
        physicsBox = new CheckBox(this);
        physicsBox.setText("物理动态");
        physicsBox.setTextColor(TEXT);
        physicsBox.setTextSize(10);
        inspectorBody.addView(physicsBox);
        inspectorBody.addView(smallButton("对象颜色…", v -> chooseColor()));
        Button apply = smallButton("应用变换 / 属性", v -> applyTransform());
        inspectorBody.addView(apply);

        inspectorBody.addView(section("地形"));
        Button terrain = smallButton("添加地形…", v -> showTerrainDialog());
        inspectorBody.addView(terrain);

        inspectorBody.addView(section("资产"));
        inspectorBody.addView(smallButton("刷新项目资产", v -> refreshAssets()));
        assetList = new LinearLayout(this);
        assetList.setOrientation(LinearLayout.VERTICAL);
        inspectorBody.addView(assetList);

        inspectorBody.addView(section("属性动画"));
        LinearLayout animationActions = new LinearLayout(this);
        animationActions.setOrientation(LinearLayout.HORIZONTAL);
        animationActions.addView(smallButton("+ 动画", v -> addAnimation()));
        inspectorBody.addView(animationActions);
        animationTimeField = numberField("1.0");
        inspectorBody.addView(tinyLabel("关键帧时间（秒）"));
        inspectorBody.addView(animationTimeField);
        LinearLayout keyActions = new LinearLayout(this);
        keyActions.setOrientation(LinearLayout.HORIZONTAL);
        keyActions.addView(smallButton("+位", v -> addAnimationKey(0)));
        keyActions.addView(smallButton("+旋", v -> addAnimationKey(1)));
        keyActions.addView(smallButton("+缩", v -> addAnimationKey(2)));
        inspectorBody.addView(keyActions);
        animationList = new LinearLayout(this);
        animationList.setOrientation(LinearLayout.VERTICAL);
        inspectorBody.addView(animationList);

        inspectorBody.addView(section("过场动画"));
        LinearLayout cutsceneActions = new LinearLayout(this);
        cutsceneActions.setOrientation(LinearLayout.HORIZONTAL);
        cutsceneActions.addView(smallButton("+ 过场", v -> addCutscene()));
        cutsceneActions.addView(smallButton("设为开场", v -> assignCutscene()));
        inspectorBody.addView(cutsceneActions);
        cutsceneTimeField = numberField("1.0");
        inspectorBody.addView(tinyLabel("镜头时间（秒）"));
        inspectorBody.addView(cutsceneTimeField);
        LinearLayout cutsceneActions2 = new LinearLayout(this);
        cutsceneActions2.setOrientation(LinearLayout.HORIZONTAL);
        cutsceneActions2.addView(smallButton("+ 镜头", v -> addCutsceneKey()));
        cutsceneActions2.addView(smallButton("视频…", v -> pickCutsceneVideo()));
        inspectorBody.addView(cutsceneActions2);
        cutsceneList = new LinearLayout(this);
        cutsceneList.setOrientation(LinearLayout.VERTICAL);
        inspectorBody.addView(cutsceneList);

        inspectorBody.addView(section("GLSL Shader"));
        inspectorBody.addView(tinyLabel("用“导入”选择预编译 .spv；\nAndroid 不运行 glslc。"));
        inspectorBody.addView(smallButton("清除场景 Shader", v -> {
            if (surface != null) surface.clearSceneShader();
            log("已清除场景自定义 Shader");
            refreshInfo();
        }));

        inspectorBody.addView(section("场景"));
        scene2DBox = new CheckBox(this);
        scene2DBox.setText("2D 画布");
        scene2DBox.setTextColor(TEXT);
        scene2DBox.setTextSize(10);
        inspectorBody.addView(scene2DBox);
        gravityBox = new CheckBox(this);
        gravityBox.setText("启用重力");
        gravityBox.setTextColor(TEXT);
        gravityBox.setTextSize(10);
        inspectorBody.addView(gravityBox);
        cameraPhysicsBox = new CheckBox(this);
        cameraPhysicsBox.setText("摄像机受重力/碰撞（Space 跳跃）");
        cameraPhysicsBox.setTextColor(TEXT);
        cameraPhysicsBox.setTextSize(10);
        inspectorBody.addView(cameraPhysicsBox);
        inspectorBody.addView(tinyLabel("光照方向 X/Y/Z"));
        LinearLayout lightRow = new LinearLayout(this);
        lightRow.setOrientation(LinearLayout.HORIZONTAL);
        lightXField = numberField("-0.45");
        lightYField = numberField("-1");
        lightZField = numberField("-0.35");
        lightRow.addView(lightXField, new LinearLayout.LayoutParams(0, dp(38), 1f));
        lightRow.addView(lightYField, new LinearLayout.LayoutParams(0, dp(38), 1f));
        lightRow.addView(lightZField, new LinearLayout.LayoutParams(0, dp(38), 1f));
        inspectorBody.addView(lightRow);
        ambientField = numberField("0.22");
        gridField = numberField("0.55");
        inspectorBody.addView(tinyLabel("环境光"));
        inspectorBody.addView(ambientField);
        inspectorBody.addView(tinyLabel("网格透明度"));
        inspectorBody.addView(gridField);
        inspectorBody.addView(smallButton("应用场景设置", v -> applySceneSettings()));

        inspectorBody.addView(section("摄像机"));
        TextView cameraHint = new TextView(this);
        cameraHint.setTextColor(MUTED);
        cameraHint.setTextSize(10);
        cameraHint.setText("双指缩放；单指拖动旋转视角；\n长按对象后按当前模式拖动。");
        inspectorBody.addView(cameraHint);

        scroll.addView(inspectorBody);
        panel.addView(scroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));
        return panel;
    }

    private void installGestures() {
        gestures = new GestureDetector(this, new GestureDetector.SimpleOnGestureListener() {
            @Override public boolean onDown(MotionEvent e) { return true; }
            @Override public void onLongPress(MotionEvent e) {
                if (surface == null) return;
                if (dragMode == 3) {
                    sculpting = true;
                    dragging = false;
                    selected = surface.sculpt(e.getX(), e.getY(), brushMode, brushRadius, brushStrength);
                    log(brushMode == 0 ? "地形抬高" : "地形压低");
                    refreshInfo();
                    return;
                }
                dragging = true;
                surface.beginDrag(e.getX(), e.getY(), dragMode);
                log(dragMode == 1 ? "长按：调整高度" : (dragMode == 2 ? "长按：旋转" : "长按：移动"));
                refreshInfo();
            }
            @Override public boolean onScroll(MotionEvent e1, MotionEvent e2, float dx, float dy) {
                if (surface == null) return true;
                if (sculpting) {
                    selected = surface.sculpt(e2.getX(), e2.getY(), brushMode, brushRadius, brushStrength);
                    return true;
                }
                if (dragging) surface.drag(-dx, -dy);
                else surface.orbit(-dx, -dy);
                return true;
            }
            @Override public boolean onSingleTapUp(MotionEvent e) {
                if (surface == null) return true;
                dragging = false;
                surface.tap(e.getX(), e.getY());
                refreshInfo();
                return true;
            }
        });
        scaleGestures = new ScaleGestureDetector(this, new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override public boolean onScale(ScaleGestureDetector detector) {
                if (surface != null) surface.zoom(detector.getScaleFactor() - 1.0f);
                return true;
            }
        });
        surface.setOnTouchListener((view, event) -> {
            if (event.getPointerCount() > 1) {
                dragging = false;
                sculpting = false;
                scaleGestures.onTouchEvent(event);
            }
            gestures.onTouchEvent(event);
            if (event.getActionMasked() == MotionEvent.ACTION_UP ||
                    event.getActionMasked() == MotionEvent.ACTION_CANCEL) {
                if (sculpting) {
                    sculpting = false;
                    if (surface != null) surface.save();
                    refreshInfo();
                }
                dragging = false;
            }
            return true;
        });
    }

    private void addCube() {
        if (surface == null) return;
        int index = surface.addCube();
        selected = index;
        refreshInfo();
        log("添加方块 #" + index);
    }

    private void showTerrainDialog() {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(18), dp(6), dp(18), 0);
        EditText resolution = numberField("64");
        EditText width = numberField("40");
        EditText depth = numberField("40");
        EditText height = numberField("4");
        layout.addView(label("分辨率（8-256 单元）")); layout.addView(resolution);
        layout.addView(label("宽度")); layout.addView(width);
        layout.addView(label("深度")); layout.addView(depth);
        layout.addView(label("高度缩放")); layout.addView(height);
        new AlertDialog.Builder(this)
                .setTitle("新建地形")
                .setView(layout)
                .setPositiveButton("生成", (dialog, which) -> {
                    if (surface == null) return;
                    selected = surface.addTerrain(parseInt(resolution, 64), parseFloat(width, 40),
                            parseFloat(depth, 40), parseFloat(height, 4));
                    refreshInfo();
                    log("生成地形 #" + selected);
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void applyTransform() {
        if (surface == null || selected < 0) return;
        surface.setName(selected, nameField.getText().toString().trim());
        surface.setTransform(selected,
                parseFloat(posX, 0), parseFloat(posY, 0), parseFloat(posZ, 0),
                parseFloat(rotX, 0), parseFloat(rotY, 0), parseFloat(rotZ, 0),
                parseFloat(scaleX, 1), parseFloat(scaleY, 1), parseFloat(scaleZ, 1));
        surface.setCollision(selected, collisionBox.isChecked());
        surface.setPhysics(selected, physicsBox.isChecked());
        surface.setLayer(selected, parseInt(layerField, 0));
        log("应用对象属性：#" + selected);
        refreshInfo();
    }

    private void applySceneSettings() {
        if (surface == null) return;
        surface.setSceneSettings(scene2DBox.isChecked(), gravityBox.isChecked(),
                cameraPhysicsBox.isChecked(), 10.0f);
        surface.setSceneAppearance(parseFloat(lightXField, -0.45f), parseFloat(lightYField, -1.0f),
                parseFloat(lightZField, -0.35f), parseFloat(ambientField, 0.22f),
                parseFloat(gridField, 0.55f));
        log("应用场景设置");
        refreshInfo();
    }

    private void chooseColor() {
        if (surface == null || selected < 0) {
            toast("请先选中对象");
            return;
        }
        final String[] names = {"橙色", "灰色", "红色", "绿色", "蓝色", "白色", "黑色"};
        final float[][] colors = {
                {0.85f, 0.50f, 0.20f, 1f}, {0.55f, 0.58f, 0.64f, 1f},
                {0.82f, 0.20f, 0.18f, 1f}, {0.20f, 0.65f, 0.32f, 1f},
                {0.18f, 0.45f, 0.85f, 1f}, {0.92f, 0.92f, 0.92f, 1f},
                {0.05f, 0.05f, 0.06f, 1f}
        };
        new AlertDialog.Builder(this)
                .setTitle("对象颜色")
                .setItems(names, (dialog, which) -> {
                    float[] c = colors[which];
                    surface.setColor(selected, c[0], c[1], c[2], c[3]);
                    log("应用颜色：" + names[which]);
                    refreshInfo();
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void newScene() {
        if (surface == null) return;
        final EditText field = numberField("新场景");
        field.setInputType(InputType.TYPE_CLASS_TEXT);
        new AlertDialog.Builder(this)
                .setTitle("新建场景")
                .setView(field)
                .setPositiveButton("创建", (dialog, which) -> {
                    int index = surface.newScene(field.getText().toString().trim());
                    log("新建场景 #" + index);
                    refreshInfo();
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void renameScene() {
        if (surface == null) return;
        final EditText field = numberField(sceneNames.isEmpty() ? "场景" : sceneNames.get(Math.max(0, Math.min(sceneIndex, sceneNames.size() - 1))));
        field.setInputType(InputType.TYPE_CLASS_TEXT);
        new AlertDialog.Builder(this)
                .setTitle("重命名当前场景")
                .setView(field)
                .setPositiveButton("保存", (dialog, which) -> {
                    surface.setSceneName(field.getText().toString().trim());
                    log("场景已重命名");
                    refreshInfo();
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void editShaderSource() {
        File shaderDir = new File(projectDir, "Assets/Shaders");
        if (!shaderDir.exists()) shaderDir.mkdirs();
        File source = new File(shaderDir, "scene.frag");
        String text;
        try {
            text = source.isFile()
                    ? new String(java.nio.file.Files.readAllBytes(source.toPath()),
                    java.nio.charset.StandardCharsets.UTF_8)
                    : "#version 450\n" +
                    "layout(set=0,binding=0) uniform FrameUniforms {\n" +
                    "  mat4 viewProjection; vec4 lightDirection; vec4 cameraPosition;\n" +
                    "} frame;\n" +
                    "layout(set=1,binding=0) uniform sampler2D albedo;\n" +
                    "layout(location=0) in vec3 vNormal;\n" +
                    "layout(location=1) in vec3 vWorldPosition;\n" +
                    "layout(location=2) in vec4 vColor;\n" +
                    "layout(location=3) in vec2 vUV;\n" +
                    "layout(location=0) out vec4 outColor;\n" +
                    "void main(){\n" +
                    "  vec3 n=normalize(vNormal);\n" +
                    "  float d=max(dot(n,normalize(-frame.lightDirection.xyz)),0.0);\n" +
                    "  vec4 t=texture(albedo,vUV);\n" +
                    "  outColor=vec4(vColor.rgb*t.rgb*(0.25+0.75*d), vColor.a*t.a);\n" +
                    "}\n";
        } catch (Exception ignored) {
            text = "#version 450\n";
        }
        EditText editor = new EditText(this);
        editor.setText(text);
        editor.setTextColor(TEXT);
        editor.setTextSize(10);
        editor.setTypeface(Typeface.MONOSPACE);
        editor.setMinLines(16);
        editor.setGravity(Gravity.TOP | Gravity.START);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(editor);
        new AlertDialog.Builder(this)
                .setTitle("GLSL 片元源码（scene.frag）")
                .setView(scroll)
                .setPositiveButton("保存源码", (dialog, which) -> {
                    try {
                        java.nio.file.Files.write(source.toPath(),
                                editor.getText().toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
                        log("GLSL 源码已保存：" + source.getAbsolutePath());
                        log("Android 不运行 glslc；请导入预编译 scene.spv 后应用到场景");
                        refreshAssets();
                    } catch (Exception error) {
                        log("GLSL 保存失败：" + error);
                    }
                })
                .setNegativeButton("取消", null)
                .setNeutralButton("导入 .frag", (dialog, which) -> {
                    Intent intent = new Intent(this, FileBrowserActivity.class);
                    intent.putExtra(FileBrowserActivity.EXTRA_START, projectDir.getAbsolutePath());
                    startActivityForResult(intent, REQUEST_IMPORT);
                })
                .show();
    }
    private void showProjectSettings() {
        File projectFile = new File(projectDir, "main.hxproj");
        Map<String, String> values = new LinkedHashMap<>();
        try {
            for (String line : java.nio.file.Files.readAllLines(projectFile.toPath(), java.nio.charset.StandardCharsets.UTF_8)) {
                int equals = line.indexOf('=');
                if (equals > 0) values.put(line.substring(0, equals), line.substring(equals + 1));
            }
        } catch (Exception ignored) {
        }
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(18), dp(6), dp(18), 0);
        EditText name = textField(values.getOrDefault("Name", "HXEngine Project"));
        EditText packageName = textField(values.getOrDefault("AndroidPackage", "com.hxengine.runtime"));
        EditText appName = textField(values.getOrDefault("AndroidAppName", values.getOrDefault("Name", "HXEngine")));
        layout.addView(tinyLabel("项目名称")); layout.addView(name);
        layout.addView(tinyLabel("Android 包名")); layout.addView(packageName);
        layout.addView(tinyLabel("Android 应用名")); layout.addView(appName);
        new AlertDialog.Builder(this)
                .setTitle("项目设置")
                .setView(layout)
                .setPositiveButton("保存", (dialog, which) -> {
                    values.put("Name", name.getText().toString().trim());
                    values.put("AndroidPackage", packageName.getText().toString().trim());
                    values.put("AndroidAppName", appName.getText().toString().trim());
                    StringBuilder out = new StringBuilder("# HXEngine project\n");
                    for (Map.Entry<String, String> entry : values.entrySet()) {
                        out.append(entry.getKey()).append('=').append(entry.getValue()).append('\n');
                    }
                    try {
                        java.nio.file.Files.write(projectFile.toPath(),
                                out.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
                        ProjectStore.syncBack(this, projectDir);
                        log("项目设置已保存（包名/应用名需重新生成模板 APK 才能反映到 Manifest）");
                    } catch (Exception error) {
                        log("项目设置保存失败：" + error);
                    }
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void switchScene() {
        if (surface == null) return;
        // Native reports scene list in refreshInfo; cycle to the next scene.
        if (sceneNames.isEmpty()) return;
        int next = (sceneIndex + 1) % sceneNames.size();
        surface.switchScene(next);
        log("切换场景：" + sceneNames.get(next));
        refreshInfo();
    }

    private void deleteScene() {
        if (surface == null) return;
        surface.deleteScene(sceneIndex);
        log("删除当前场景");
        refreshInfo();
    }

    private void resetCamera() {
        // Re-selecting and a small orbit is not a true reset; native handles
        // the scene camera reset through the next JNI method.
        if (surface != null) surface.resetCamera();
        log("重置编辑器视角");
    }

    private void openImportBrowser() {
        Intent intent = new Intent(this, FileBrowserActivity.class);
        // Start at shared storage so importing from /storage/emulated/0 is the
        // primary path; the in-app shortcuts cover the project and private dirs.
        intent.putExtra(FileBrowserActivity.EXTRA_START,
                Environment.getExternalStorageDirectory().getAbsolutePath());
        intent.putExtra(FileBrowserActivity.EXTRA_PROJECT, projectDir.getAbsolutePath());
        startActivityForResult(intent, REQUEST_IMPORT);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQUEST_CUTSCENE_VIDEO) {
            if (resultCode != RESULT_OK || data == null) return;
            String path = data.getStringExtra(FileBrowserActivity.EXTRA_PATH);
            if (path == null) return;
            File source = new File(path);
            File directory = new File(projectDir, "Assets/Videos");
            if (!directory.exists()) directory.mkdirs();
            File target = new File(directory, source.getName());
            try {
                copyFile(source, target);
                String relative = "Assets/Videos/" + target.getName();
                if (surface != null) {
                    surface.runWhenReady(() -> surface.setCutsceneVideo(selectedCutscene, relative));
                }
                log("过场视频已设置：" + relative);
                refreshAssets();
                refreshInfo();
            } catch (Exception error) {
                log("过场视频设置失败：" + error);
            }
            return;
        }
        if (requestCode != REQUEST_IMPORT || resultCode != RESULT_OK || data == null) return;
        String path = data.getStringExtra(FileBrowserActivity.EXTRA_PATH);
        if (path == null) return;
        File source = new File(path);
        if (source.getName().toLowerCase(Locale.US).endsWith(".pmx")) {
            importPmx(source);
            return;
        }
        String lowerName = source.getName().toLowerCase(Locale.US);
        if (lowerName.endsWith(".gif")) {
            importGif(source);
            return;
        }
        if (lowerName.endsWith(".fbx") || lowerName.endsWith(".gltf") || lowerName.endsWith(".glb")
                || lowerName.endsWith(".dae")) {
            importAssimpModel(source);
            return;
        }
        boolean shader = source.getName().toLowerCase(Locale.US).endsWith(".spv")
                || source.getName().toLowerCase(Locale.US).endsWith(".frag");
        File directory = new File(projectDir, shader ? "Assets/Shaders" : "Assets/Imported");
        if (!directory.exists()) directory.mkdirs();
        File target = new File(directory, source.getName());
        int suffix = 1;
        while (target.exists()) {
            target = new File(directory, source.getName() + "." + suffix++);
        }
        try {
            copyFile(source, target);
            log("已导入：" + source.getAbsolutePath() + " → " + target.getAbsolutePath());
            if (surface != null) {
                final int applyIndex = selected;
                final File importedTarget = target;
                surface.runWhenReady(() -> {
                    int index = applyIndex;
                    if (index < 0) index = surface.addCube();
                    selected = index;
                    String name = importedTarget.getName().toLowerCase(Locale.US);
                    String relative = "Assets/Imported/" + importedTarget.getName();
                    if (name.endsWith(".png") || name.endsWith(".jpg") || name.endsWith(".jpeg")
                            || name.endsWith(".bmp") || name.endsWith(".tga")) {
                        surface.setTexture(index, relative);
                        log("已应用到对象贴图：" + relative);
                    } else if (name.endsWith(".obj")) {
                        surface.setModel(index, relative);
                        log("已应用到对象模型：" + relative);
                    }
                    if (name.endsWith(".spv")) {
                        surface.setSceneShader("Assets/Shaders/" + importedTarget.getName(), "");
                        log("已应用场景 SPIR-V Shader：" + importedTarget.getName());
                    }
                });
            }
            Toast.makeText(this, "已导入到项目 Assets/Imported", Toast.LENGTH_LONG).show();
            refreshAssets();
            refreshInfo();
        } catch (Exception error) {
            log("导入失败：" + error);
            Toast.makeText(this, "导入失败：" + error, Toast.LENGTH_LONG).show();
        }
    }

    private void importPmx(File source) {
        AlertDialog progress = new AlertDialog.Builder(this)
                .setTitle("导入 PMX")
                .setMessage("解析 PMX 并生成静态 OBJ…")
                .setCancelable(false)
                .create();
        progress.show();
        new Thread(() -> {
            try {
                PmxConverter.Result result = PmxConverter.convert(source, projectDir);
                runOnUiThread(() -> {
                    progress.dismiss();
                    if (surface != null) {
                        surface.runWhenReady(() -> {
                            if (result.objRelative != null) {
                                if (selected < 0) selected = surface.addCube();
                                surface.setModel(selected, result.objRelative);
                                if (result.textureRelative != null && !result.textureRelative.isEmpty()) {
                                    surface.setTexture(selected, result.textureRelative);
                                }
                            }
                            log("PMX 已转换：" + result.objRelative);
                            refreshAssets();
                            refreshInfo();
                            Toast.makeText(this, "PMX 已转换为 OBJ 并应用", Toast.LENGTH_LONG).show();
                        });
                    }
                });
            } catch (Exception error) {
                runOnUiThread(() -> {
                    progress.dismiss();
                    log("PMX 导入失败：" + error);
                    Toast.makeText(this, "PMX 导入失败：" + error.getMessage(), Toast.LENGTH_LONG).show();
                });
            }
        }, "HXPmxImport").start();
    }

    private void importGif(File source) {
        AlertDialog progress = new AlertDialog.Builder(this)
                .setTitle("导入 GIF")
                .setMessage("拆分为帧序列…")
                .setCancelable(false)
                .create();
        progress.show();
        new Thread(() -> {
            try {
                GifImporter.Result result = GifImporter.convert(source, projectDir);
                runOnUiThread(() -> {
                    progress.dismiss();
                    if (surface != null) {
                        surface.runWhenReady(() -> {
                            if (selected < 0) selected = surface.addCube();
                            surface.setFrameAnimation(selected, result.directory, result.frames, 12.0f);
                            log("GIF 已拆分：" + result.directory + "（" + result.frames + " 帧）");
                            refreshAssets();
                            refreshInfo();
                        });
                    }
                });
            } catch (Exception error) {
                runOnUiThread(() -> {
                    progress.dismiss();
                    log("GIF 导入失败：" + error);
                    Toast.makeText(this, "GIF 导入失败：" + error.getMessage(), Toast.LENGTH_LONG).show();
                });
            }
        }, "HXGifImport").start();
    }

    private void importAssimpModel(File source) {
        AlertDialog progress = new AlertDialog.Builder(this)
                .setTitle("导入模型")
                .setMessage("Assimp 烘焙为 .hxskel…")
                .setCancelable(false)
                .create();
        progress.show();
        if (surface == null) return;
        surface.runWhenReady(() -> new Thread(() -> {
            int index = surface.importModel(source.getAbsolutePath());
            runOnUiThread(() -> {
                progress.dismiss();
                if (index >= 0) {
                    selected = index;
                    log("Assimp 模型已导入：" + source.getName());
                    refreshAssets();
                    refreshInfo();
                    Toast.makeText(this, "模型已烘焙并应用", Toast.LENGTH_LONG).show();
                } else {
                    log("模型导入失败：" + source.getName());
                    Toast.makeText(this, "模型导入失败，查看控制台", Toast.LENGTH_LONG).show();
                }
            });
        }, "HXAssimpImport").start());
    }

    private static void copyFile(File source, File target) throws Exception {
        try (java.io.InputStream in = new java.io.FileInputStream(source);
             java.io.OutputStream out = new java.io.FileOutputStream(target)) {
            byte[] buffer = new byte[128 * 1024];
            int read;
            while ((read = in.read(buffer)) > 0) out.write(buffer, 0, read);
        }
    }

    private void refreshAssets() {
        if (assetList == null || projectDir == null) return;
        assetList.removeAllViews();
        File assets = new File(projectDir, "Assets");
        List<File> files = new ArrayList<>();
        collectAssets(assets, files);
        java.util.Collections.sort(files, (a, b) ->
                a.getName().compareToIgnoreCase(b.getName()));
        if (files.isEmpty()) {
            TextView empty = tinyLabel("暂无资产；使用顶部“导入”添加");
            assetList.addView(empty);
            return;
        }
        int limit = Math.min(files.size(), 80);
        for (int i = 0; i < limit; ++i) {
            File file = files.get(i);
            String relative = projectDir.toURI().relativize(file.toURI()).getPath();
            TextView row = new TextView(this);
            row.setText(file.getName());
            row.setTextColor(TEXT);
            row.setTextSize(10);
            row.setPadding(dp(6), dp(6), dp(6), dp(6));
            row.setBackgroundColor(Color.rgb(37, 42, 52));
            row.setOnClickListener(v -> applyAsset(file, relative));
            assetList.addView(row);
        }
    }

    private void collectAssets(File current, List<File> out) {
        File[] children = current.listFiles();
        if (children == null) return;
        for (File child : children) {
            if (child.isDirectory()) collectAssets(child, out);
            else out.add(child);
        }
    }

    private void applyAsset(File file, String relative) {
        if (surface == null || selected < 0) {
            toast("请先在层级或视口选中一个对象");
            return;
        }
        String name = file.getName().toLowerCase(Locale.US);
        if (name.endsWith(".png") || name.endsWith(".jpg") || name.endsWith(".jpeg")
                || name.endsWith(".bmp") || name.endsWith(".tga")) {
            surface.setTexture(selected, relative);
            log("应用贴图：" + relative);
        } else if (name.endsWith(".obj") || name.endsWith(".hxskel")) {
            surface.setModel(selected, relative);
            log("应用模型：" + relative);
        } else {
            toast("当前对象只能应用图片/OBJ/HXSKEL 资产");
            return;
        }
        refreshInfo();
    }

    private void addAnimation() {
        if (surface == null) return;
        final EditText field = numberField("动画");
        field.setInputType(InputType.TYPE_CLASS_TEXT);
        new AlertDialog.Builder(this)
                .setTitle("新建属性动画")
                .setView(field)
                .setPositiveButton("创建", (dialog, which) -> {
                    int index = surface.addAnimation(field.getText().toString().trim());
                    selectedAnimation = index;
                    log("新建动画 #" + index);
                    refreshInfo();
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void addAnimationKey(int target) {
        if (surface == null || selectedAnimation < 0) {
            toast("请先创建/选择动画");
            return;
        }
        if (selected < 0) {
            toast("请先选中对象");
            return;
        }
        float time = parseFloat(animationTimeField, 1.0f);
        surface.addAnimationKey(selectedAnimation, target, time);
        log("已添加关键帧：" + targetName(target) + " @" + time + "s");
        refreshInfo();
    }

    private String targetName(int target) {
        return target == 0 ? "位置" : (target == 1 ? "旋转" : "缩放");
    }

    private void addCutscene() {
        if (surface == null) return;
        final EditText field = numberField("过场");
        field.setInputType(InputType.TYPE_CLASS_TEXT);
        new AlertDialog.Builder(this)
                .setTitle("新建过场动画")
                .setView(field)
                .setPositiveButton("创建", (dialog, which) -> {
                    selectedCutscene = surface.addCutscene(field.getText().toString().trim());
                    log("新建过场 #" + selectedCutscene);
                    refreshInfo();
                })
                .setNegativeButton("取消", null)
                .show();
    }

    private void addCutsceneKey() {
        if (surface == null || selectedCutscene < 0) {
            toast("请先创建/选择过场");
            return;
        }
        float time = parseFloat(cutsceneTimeField, 1.0f);
        surface.addCutsceneKey(selectedCutscene, time);
        log("添加镜头关键帧 @" + time + "s");
        refreshInfo();
    }

    private void pickCutsceneVideo() {
        if (surface == null || selectedCutscene < 0) {
            toast("请先创建/选择过场");
            return;
        }
        Intent intent = new Intent(this, FileBrowserActivity.class);
        intent.putExtra(FileBrowserActivity.EXTRA_START,
                Environment.getExternalStorageDirectory().getAbsolutePath());
        startActivityForResult(intent, REQUEST_CUTSCENE_VIDEO);
    }

    private void assignCutscene() {
        if (surface == null || selectedCutscene < 0) {
            toast("请先创建/选择过场");
            return;
        }
        surface.assignCutscene(selectedCutscene, true);
        log("设为场景开场过场");
        refreshInfo();
    }

    private void refreshCutscenes(JSONArray cutscenes) {
        if (cutsceneList == null) return;
        StringBuilder signature = new StringBuilder();
        for (int i = 0; i < cutscenes.length(); ++i) {
            try {
                signature.append(cutscenes.getJSONObject(i).optString("name")).append(',');
            } catch (Exception ignored) {
            }
        }
        if (signature.toString().equals(cutsceneSignature)) return;
        cutsceneSignature = signature.toString();
        cutsceneList.removeAllViews();
        if (cutscenes.length() == 0) {
            cutsceneList.addView(tinyLabel("暂无过场"));
            return;
        }
        for (int i = 0; i < cutscenes.length(); ++i) {
            try {
                JSONObject cutscene = cutscenes.getJSONObject(i);
                TextView row = new TextView(this);
                row.setText((i == selectedCutscene ? "▶ " : "   ") + cutscene.optString("name")
                        + "  " + cutscene.optInt("keys") + " 镜头");
                row.setTextColor(i == selectedCutscene ? ACCENT : TEXT);
                row.setTextSize(10);
                row.setPadding(dp(6), dp(6), dp(6), dp(6));
                final int index = i;
                row.setOnClickListener(v -> {
                    selectedCutscene = index;
                    log("选中过场 #" + index);
                    refreshInfo();
                });
                row.setOnLongClickListener(v -> {
                    if (surface != null) surface.deleteCutscene(index);
                    selectedCutscene = -1;
                    log("删除过场 #" + index);
                    refreshInfo();
                    return true;
                });
                cutsceneList.addView(row);
            } catch (Exception ignored) {
            }
        }
    }

    private void refreshAnimations(JSONArray animations) {        if (animationList == null) return;
        StringBuilder signature = new StringBuilder();
        for (int i = 0; i < animations.length(); ++i) {
            try {
                signature.append(animations.getJSONObject(i).optString("name")).append(',');
            } catch (Exception ignored) {
            }
        }
        if (signature.toString().equals(animationSignature)) return;
        animationSignature = signature.toString();
        animationList.removeAllViews();
        if (animations.length() == 0) {
            animationList.addView(tinyLabel("暂无动画"));
            return;
        }
        for (int i = 0; i < animations.length(); ++i) {
            try {
                JSONObject animation = animations.getJSONObject(i);
                TextView row = new TextView(this);
                row.setText((i == selectedAnimation ? "▶ " : "   ") + animation.optString("name")
                        + "  " + String.format(Locale.US, "%.1fs", animation.optDouble("duration")));
                row.setTextColor(i == selectedAnimation ? ACCENT : TEXT);
                row.setTextSize(10);
                row.setPadding(dp(6), dp(6), dp(6), dp(6));
                final int index = i;
                row.setOnClickListener(v -> {
                    selectedAnimation = index;
                    if (surface != null) surface.assignAnimation(index);
                    log("应用动画 #" + index);
                    refreshInfo();
                });
                row.setOnLongClickListener(v -> {
                    if (surface != null) surface.deleteAnimation(index);
                    selectedAnimation = -1;
                    log("删除动画 #" + index);
                    refreshInfo();
                    return true;
                });
                animationList.addView(row);
            } catch (Exception ignored) {
            }
        }
    }

    private void showHelp() {
        String text = "HXEngine Android 编辑器\n\n"
                + "【布局】\n"
                + "左侧：场景层级，点击选中对象。\n"
                + "中间：Vulkan 视口 + 顶部工具条 + 下方控制台。\n"
                + "右侧：检查器，编辑选中对象的名称、位置/旋转/缩放、碰撞箱、物理与场景设置。\n\n"
                + "【场景】\n"
                + "左侧场景行：+ 新建、⇄ 切换、× 删除。\n\n"
                + "【触屏】\n"
                + "点击视口：拾取对象。\n"
                + "长按对象后拖动：按“移动 / 高度 / 旋转”模式编辑。\n"
                + "选择“抬笔/压笔/平滑”后长按地形：雕刻高度。\n"
                + "单指拖动空白处：旋转视角。\n"
                + "双指缩放：前后移动视角。\n\n"
                + "【文件导入】\n"
                + "点击顶部“导入”，在内置 GUI 文件管理器中浏览项目、应用目录或内部存储，"
                + "选择文件后复制到项目 Assets/Imported。\n\n"
                + "【构建】\n"
                + "点击“构建 APK”输出 arm64 APK 到 /storage/emulated/0/HXEngine/。\n"
                + "首次使用需在“组件”中安装 JDK 21 等组件；官方 x86_64 SDK 主机工具"
                + "不能在 arm64 Android 上直接执行，内置打包器使用预编译 arm64 运行时模板。\n";
        new AlertDialog.Builder(this)
                .setTitle("使用说明")
                .setMessage(text)
                .setPositiveButton("好", null)
                .show();
    }

    private void showToolchainDialog() {
        ToolchainManager manager = new ToolchainManager(this);
        StringBuilder text = new StringBuilder("安装目录：\n" + manager.root() + "\n\n");
        for (ToolchainManager.Component component : ToolchainManager.COMPONENTS) {
            text.append(manager.isInstalled(component.id) ? "✓ " : "○ ")
                    .append(component.label).append('\n');
        }
        if (!manager.hostWarning().isEmpty()) text.append('\n').append(manager.hostWarning());
        new AlertDialog.Builder(this)
                .setTitle("自举组件")
                .setMessage(text.toString())
                .setPositiveButton("下载/解压", (dialog, which) -> {
                    AlertDialog progress = new AlertDialog.Builder(this)
                            .setTitle("安装组件").setMessage("准备中…").setCancelable(false).create();
                    progress.show();
                    manager.downloadAll(new ToolchainManager.Progress() {
                        @Override public void onProgress(String message, int percent) {
                            runOnUiThread(() -> progress.setMessage(message + "\n" + percent + "%"));
                        }
                        @Override public void onFinished(boolean success, String message) {
                            runOnUiThread(() -> {
                                progress.dismiss();
                                log(message);
                                new AlertDialog.Builder(MainActivity.this)
                                        .setTitle(success ? "完成" : "失败")
                                        .setMessage(message).setPositiveButton("好", null).show();
                            });
                        }
                    });
                })
                .setNegativeButton("关闭", null).show();
    }

    private void buildApk() {
        if (projectDir == null) return;
        if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
            try {
                startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                        Uri.parse("package:" + getPackageName())));
            } catch (Exception ignored) {
                Toast.makeText(this, "未授予内部存储权限，将输出到应用外部目录", Toast.LENGTH_LONG).show();
            }
        }
        AlertDialog progress = new AlertDialog.Builder(this)
                .setTitle("构建 Android arm64 APK").setMessage("准备打包…").setCancelable(false).create();
        progress.show();
        new ApkBuilder(this).build(projectDir, new ApkBuilder.Progress() {
            @Override public void onProgress(String message, int percent) {
                runOnUiThread(() -> progress.setMessage(message + "\n" + percent + "%"));
            }
            @Override public void onFinished(boolean success, String message, File output) {
                runOnUiThread(() -> {
                    progress.dismiss();
                    log(message);
                    new AlertDialog.Builder(MainActivity.this)
                            .setTitle(success ? "构建完成" : "构建未完成")
                            .setMessage(message + (output == null ? "" : "\n\n" + output.getAbsolutePath()))
                            .setPositiveButton("好", null).show();
                });
            }
        });
    }

    private void refreshInfo() {
        if (surface == null) return;
        String raw = surface.info();
        if (raw == null) return;
        try {
            JSONObject object = new JSONObject(raw);
            if (!object.optBoolean("ready")) return;
            String scene = object.optString("scene", "场景");
            selected = object.optInt("selected", -1);
            sceneIndex = object.optInt("sceneIndex", 0);
            sceneLabel.setText(scene + "  #" + (sceneIndex + 1));
            JSONArray scenes = object.optJSONArray("scenes");
            sceneNames.clear();
            if (scenes != null) {
                for (int i = 0; i < scenes.length(); ++i) {
                    sceneNames.add(scenes.getJSONObject(i).optString("name"));
                }
            }
            if (!scene2DBox.hasFocus()) scene2DBox.setChecked(object.optInt("is2D", 0) == 1);
            if (!gravityBox.hasFocus()) gravityBox.setChecked(object.optInt("gravity", 0) == 1);
            if (!cameraPhysicsBox.hasFocus()) cameraPhysicsBox.setChecked(object.optInt("cameraPhysics", 0) == 1);
            if (!lightXField.hasFocus()) lightXField.setText(String.format(Locale.US, "%.2f", object.optDouble("lightX", -0.45)));
            if (!lightYField.hasFocus()) lightYField.setText(String.format(Locale.US, "%.2f", object.optDouble("lightY", -1.0)));
            if (!lightZField.hasFocus()) lightZField.setText(String.format(Locale.US, "%.2f", object.optDouble("lightZ", -0.35)));
            if (!ambientField.hasFocus()) ambientField.setText(String.format(Locale.US, "%.2f", object.optDouble("ambient", 0.22)));
            if (!gridField.hasFocus()) gridField.setText(String.format(Locale.US, "%.2f", object.optDouble("gridAlpha", 0.55)));
            JSONArray animations = object.optJSONArray("animations");
            if (animations != null) refreshAnimations(animations);
            JSONArray cutscenes = object.optJSONArray("cutscenes");
            if (cutscenes != null) refreshCutscenes(cutscenes);

            JSONArray entities = object.optJSONArray("entities");
            if (entities == null) return;
            String signature = scene + "|" + selected + "|";
            for (int i = 0; i < entities.length(); ++i) signature += entities.getJSONObject(i).optString("name") + ",";
            if (!signature.equals(hierarchySignature)) {
                hierarchySignature = signature;
                rebuildHierarchy(entities);
            }
            if (selected >= 0 && selected < entities.length()) {
                JSONObject entity = entities.getJSONObject(selected);
                selectionText.setText("对象：" + entity.optString("name") + "\n索引：" + selected
                        + (entity.optInt("terrain", 0) == 1 ? "（地形）" : ""));
                statusText.setText("场景：" + scene);
                if (!nameField.hasFocus()) nameField.setText(entity.optString("name"));
                if (!posX.hasFocus()) posX.setText(String.format(Locale.US, "%.2f", entity.optDouble("x")));
                if (!posY.hasFocus()) posY.setText(String.format(Locale.US, "%.2f", entity.optDouble("y")));
                if (!posZ.hasFocus()) posZ.setText(String.format(Locale.US, "%.2f", entity.optDouble("z")));
                if (!rotX.hasFocus()) rotX.setText(String.format(Locale.US, "%.2f", entity.optDouble("rx")));
                if (!rotY.hasFocus()) rotY.setText(String.format(Locale.US, "%.2f", entity.optDouble("ry")));
                if (!rotZ.hasFocus()) rotZ.setText(String.format(Locale.US, "%.2f", entity.optDouble("rz")));
                if (!scaleX.hasFocus()) scaleX.setText(String.format(Locale.US, "%.2f", entity.optDouble("sx")));
                if (!scaleY.hasFocus()) scaleY.setText(String.format(Locale.US, "%.2f", entity.optDouble("sy")));
                if (!scaleZ.hasFocus()) scaleZ.setText(String.format(Locale.US, "%.2f", entity.optDouble("sz")));
                collisionBox.setChecked(entity.optInt("collision", 0) == 1);
                physicsBox.setChecked(entity.optInt("physics", 0) == 1);
                if (!layerField.hasFocus()) layerField.setText(String.valueOf(entity.optInt("layer", 0)));
            } else {
                selectionText.setText("未选中对象");
                statusText.setText("场景：" + scene);
            }
            String tail = surface.logTail();
            if (tail != null && !tail.equals(nativeLog)) {
                nativeLog = tail;
                consoleText.setText(console + tail);
            }
        } catch (Exception error) {
            statusText.setText("场景信息错误：" + error.getMessage());
        }
    }

    private void rebuildHierarchy(JSONArray entities) {
        hierarchyList.removeAllViews();
        for (int i = 0; i < entities.length(); ++i) {
            try {
                JSONObject entity = entities.getJSONObject(i);
                TextView row = new TextView(this);
                row.setText((i == selected ? "▶ " : "   ") + entity.optString("name"));
                row.setTextColor(i == selected ? ACCENT : TEXT);
                row.setTextSize(12);
                row.setPadding(dp(8), dp(8), dp(8), dp(8));
                row.setBackgroundColor(i == selected ? Color.rgb(58, 52, 40) : Color.TRANSPARENT);
                final int index = i;
                row.setOnClickListener(v -> {
                    if (surface != null) surface.setSelected(index);
                    refreshInfo();
                    log("选中对象 #" + index);
                });
                hierarchyList.addView(row);
            } catch (Exception ignored) {
            }
        }
    }

    private void log(String message) {
        console += "[" + clock.format(new Date()) + "] " + message + "\n";
        String[] lines = console.split("\n");
        if (lines.length > 120) {
            StringBuilder builder = new StringBuilder();
            for (int i = lines.length - 120; i < lines.length; ++i) builder.append(lines[i]).append('\n');
            console = builder.toString();
        }
        if (consoleText != null) consoleText.setText(console);
    }

    private TextView header(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(TEXT);
        view.setTextSize(13);
        view.setTypeface(Typeface.DEFAULT_BOLD);
        view.setGravity(Gravity.CENTER_VERTICAL);
        view.setPadding(dp(10), 0, 0, 0);
        view.setBackgroundColor(HEADER);
        return view;
    }

    private TextView section(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(ACCENT);
        view.setTextSize(11);
        view.setPadding(0, dp(10), 0, dp(2));
        return view;
    }

    private Button smallButton(String text, View.OnClickListener action) {
        Button button = new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11);
        button.setTextColor(TEXT);
        button.setBackgroundColor(Color.rgb(55, 61, 75));
        button.setPadding(dp(8), 0, dp(8), 0);
        button.setMinHeight(0);
        button.setMinimumHeight(0);
        button.setMinWidth(0);
        button.setMinimumWidth(0);
        button.setOnClickListener(action);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, dp(32));
        params.setMargins(dp(2), dp(4), dp(2), dp(4));
        button.setLayoutParams(params);
        return button;
    }

    private EditText numberField(String value) {
        EditText field = new EditText(this);
        field.setInputType(InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL
                | InputType.TYPE_NUMBER_FLAG_SIGNED);
        field.setText(value);
        field.setTextColor(TEXT);
        field.setTextSize(11);
        field.setBackgroundColor(Color.rgb(42, 47, 59));
        field.setPadding(dp(4), 0, dp(4), 0);
        return field;
    }

    private EditText textField(String value) {
        EditText field = numberField(value);
        field.setInputType(InputType.TYPE_CLASS_TEXT);
        return field;
    }

    private View vecRow(String l1, EditText f1, String l2, EditText f2, String l3, EditText f3) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        row.addView(tinyLabel(l1));
        row.addView(f1, new LinearLayout.LayoutParams(0, dp(38), 1f));
        row.addView(tinyLabel(l2));
        row.addView(f2, new LinearLayout.LayoutParams(0, dp(38), 1f));
        row.addView(tinyLabel(l3));
        row.addView(f3, new LinearLayout.LayoutParams(0, dp(38), 1f));
        return row;
    }

    private TextView tinyLabel(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(MUTED);
        view.setTextSize(9);
        return view;
    }

    private TextView label(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextColor(MUTED);
        return view;
    }

    private static int parseInt(EditText field, int fallback) {
        try { return Integer.parseInt(field.getText().toString().trim()); }
        catch (Exception ignored) { return fallback; }
    }

    private static float parseFloat(EditText field, float fallback) {
        try { return Float.parseFloat(field.getText().toString().trim()); }
        catch (Exception ignored) { return fallback; }
    }

    private void enterFullscreen() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    @Override public void onEditorSurfaceReady() {
        runOnUiThread(() -> {
            statusText.setText("Vulkan 视口已就绪");
            log("Vulkan 编辑器初始化完成");
            refreshInfo();
        });
    }

    @Override public void onEditorSurfaceFailed(String message) {
        runOnUiThread(() -> {
            statusText.setText(message);
            log("初始化失败：" + message);
            Toast.makeText(this, message, Toast.LENGTH_LONG).show();
        });
    }

    @Override protected void onResume() {
        super.onResume();
        enterFullscreen();
    }

    private int dp(int value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private void toast(String text) {
        runOnUiThread(() -> Toast.makeText(this, text, Toast.LENGTH_SHORT).show());
    }
}
