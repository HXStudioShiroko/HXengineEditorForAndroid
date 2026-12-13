package com.hxengine.editor;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.BufferedWriter;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.nio.charset.Charset;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Minimal PMX (MMD) -> OBJ converter for the Android editor.
 *
 * It parses PMX vertices/normals/UVs/faces/materials/textures and writes a
 * static OBJ plus optional MTL/textures. Bones, morphs, physics and VMD motion
 * are intentionally not consumed; those remain desktop/Assimp features.
 */
public final class PmxConverter {
    public static final class Result {
        public final String objRelative;
        public final String textureRelative;
        Result(String objRelative, String textureRelative) {
            this.objRelative = objRelative;
            this.textureRelative = textureRelative;
        }
    }

    private final DataInputStream in;
    private int vertexIndexSize;
    private int textureIndexSize;
    private int materialIndexSize;
    private int boneIndexSize;
    private int morphIndexSize;
    private int rigidBodyIndexSize;
    private int additionalUv;
    private Charset textCharset = StandardCharsets.UTF_8;
    private int vertexCount;
    private int faceIndexCount;
    private final List<float[]> positions = new ArrayList<>();
    private final List<float[]> normals = new ArrayList<>();
    private final List<float[]> uvs = new ArrayList<>();
    private int[] faces;
    private final List<String> textures = new ArrayList<>();
    private static final class Material {
        String name;
        float[] diffuse;
        int textureIndex;
        int faceCount;
    }
    private final List<Material> materials = new ArrayList<>();

    private PmxConverter(File file) throws IOException {
        in = new DataInputStream(new BufferedInputStream(new FileInputStream(file)));
    }

    public static Result convert(File pmx, File projectRoot) throws IOException {
        PmxConverter converter = new PmxConverter(pmx);
        try {
            converter.parse();
            return converter.writeObj(pmx, projectRoot);
        } finally {
            converter.in.close();
        }
    }

    private void parse() throws IOException {
        byte[] magic = new byte[4];
        in.readFully(magic);
        if (magic[0] != 'P' || magic[1] != 'M' || magic[2] != 'X' || magic[3] != ' ') {
            throw new IOException("不是 PMX 文件");
        }
        float version = readFloat();
        if (version < 1.9f || version > 2.2f) throw new IOException("不支持的 PMX 版本：" + version);
        int headerSize = readU8();
        byte[] settings = new byte[headerSize];
        in.readFully(settings);
        if (settings.length < 8) throw new IOException("PMX header 损坏");
        textCharset = settings[0] == 0 ? StandardCharsets.UTF_16LE : StandardCharsets.UTF_8;
        additionalUv = settings[1] & 0xFF;
        vertexIndexSize = settings[2] & 0xFF;
        textureIndexSize = settings[3] & 0xFF;
        materialIndexSize = settings[4] & 0xFF;
        boneIndexSize = settings[5] & 0xFF;
        morphIndexSize = settings[6] & 0xFF;
        rigidBodyIndexSize = settings[7] & 0xFF;
        readString(); // model name
        readString(); // english name
        readString(); // comment
        readString(); // english comment

        vertexCount = readInt();
        if (vertexCount < 0 || vertexCount > 2_000_000) throw new IOException("PMX 顶点数量异常");
        for (int i = 0; i < vertexCount; ++i) {
            positions.add(new float[]{readFloat(), readFloat(), readFloat()});
            normals.add(new float[]{readFloat(), readFloat(), readFloat()});
            uvs.add(new float[]{readFloat(), readFloat()});
            for (int u = 0; u < additionalUv * 4; ++u) readFloat();
            int weightType = readU8();
            switch (weightType) {
                case 0: skip(boneIndexSize); break;
                case 1: skip(boneIndexSize * 2); skip(4); break;
                case 2: skip(boneIndexSize * 4); skip(16); break;
                case 3: skip(boneIndexSize * 2); skip(4 + 9 * 4); break;
                case 4: skip(boneIndexSize * 4); skip(16); break;
                default: throw new IOException("未知 PMX 权重类型 " + weightType);
            }
            readFloat(); // edge scale
        }
        faceIndexCount = readInt();
        if (faceIndexCount < 0 || faceIndexCount > 30_000_000) throw new IOException("PMX 面数量异常");
        faces = new int[faceIndexCount];
        for (int i = 0; i < faceIndexCount; ++i) faces[i] = readIndex(vertexIndexSize, false);
        int textureCount = readInt();
        if (textureCount < 0 || textureCount > 100000) throw new IOException("PMX 贴图数量异常");
        for (int i = 0; i < textureCount; ++i) textures.add(readString());
        int materialCount = readInt();
        if (materialCount < 0 || materialCount > 100000) throw new IOException("PMX 材质数量异常");
        for (int i = 0; i < materialCount; ++i) {
            Material material = new Material();
            material.name = readString();
            readString(); // english
            material.diffuse = new float[]{readFloat(), readFloat(), readFloat(), readFloat()};
            readFloat(); readFloat(); readFloat(); // specular
            readFloat(); // specular strength
            readFloat(); readFloat(); readFloat(); // ambient
            readU8(); // flags
            for (int c = 0; c < 4; ++c) readFloat(); // edge color
            readFloat(); // edge size
            material.textureIndex = readIndex(textureIndexSize, true);
            readIndex(textureIndexSize, true); // sphere
            readU8(); // sphere mode
            int toonFlag = readU8();
            if (toonFlag == 0) readIndex(textureIndexSize, true);
            else readU8();
            readString(); // memo
            material.faceCount = readInt();
            materials.add(material);
        }
    }

    private Result writeObj(File pmx, File projectRoot) throws IOException {
        String sourceName = pmx.getName();
        String stem = sourceName.replaceFirst("(?i)\\.pmx$", "");
        File targetDir = new File(projectRoot, "Assets/Imported");
        if (!targetDir.exists()) targetDir.mkdirs();
        File obj = new File(targetDir, stem + ".obj");
        File mtl = new File(targetDir, stem + ".mtl");
        File textureDir = new File(targetDir, stem + "_tex");
        String firstTextureRelative = "";

        // Copy textures first so MTL can reference a stable relative name.
        List<String> textureNames = new ArrayList<>();
        for (String texture : textures) {
            String normalized = texture.replace('\\', '/');
            File source = new File(pmx.getParentFile(), normalized);
            String targetName = new File(normalized).getName();
            if (source.isFile()) {
                if (!textureDir.exists()) textureDir.mkdirs();
                File target = new File(textureDir, targetName);
                try (FileInputStream input = new FileInputStream(source);
                     FileOutputStream output = new FileOutputStream(target)) {
                    byte[] buffer = new byte[128 * 1024];
                    int read;
                    while ((read = input.read(buffer)) > 0) output.write(buffer, 0, read);
                }
                if (firstTextureRelative.isEmpty()) {
                    firstTextureRelative = "Assets/Imported/" + stem + "_tex/" + targetName;
                }
            }
            textureNames.add(targetName);
        }

        try (BufferedWriter out = new BufferedWriter(new OutputStreamWriter(
                new FileOutputStream(obj), StandardCharsets.UTF_8), 1 << 20)) {
            out.write("# HXEngine PMX static conversion\n");
            out.write("mtllib " + mtl.getName() + "\n");
            for (int i = 0; i < positions.size(); ++i) {
                float[] p = positions.get(i);
                out.write(String.format(Locale.US, "v %.6f %.6f %.6f\n", p[0], p[1], p[2]));
            }
            for (int i = 0; i < uvs.size(); ++i) {
                float[] uv = uvs.get(i);
                out.write(String.format(Locale.US, "vt %.6f %.6f\n", uv[0], 1.0f - uv[1]));
            }
            for (int i = 0; i < normals.size(); ++i) {
                float[] n = normals.get(i);
                out.write(String.format(Locale.US, "vn %.6f %.6f %.6f\n", n[0], n[1], n[2]));
            }
            int faceCursor = 0;
            for (int m = 0; m < materials.size(); ++m) {
                Material material = materials.get(m);
                out.write("g material_" + m + "\n");
                out.write("usemtl material_" + m + "\n");
                int count = Math.min(Math.max(0, material.faceCount), faceIndexCount - faceCursor);
                for (int f = 0; f + 2 < count; f += 3) {
                    int a = faces[faceCursor + f] + 1;
                    int b = faces[faceCursor + f + 1] + 1;
                    int c = faces[faceCursor + f + 2] + 1;
                    out.write("f " + a + "/" + a + "/" + a + " "
                            + b + "/" + b + "/" + b + " "
                            + c + "/" + c + "/" + c + "\n");
                }
                faceCursor += Math.max(0, count);
            }
        }

        try (BufferedWriter out = new BufferedWriter(new OutputStreamWriter(
                new FileOutputStream(mtl), StandardCharsets.UTF_8))) {
            for (int m = 0; m < materials.size(); ++m) {
                Material material = materials.get(m);
                out.write("newmtl material_" + m + "\n");
                float[] d = material.diffuse;
                out.write(String.format(Locale.US, "Kd %.4f %.4f %.4f\n", d[0], d[1], d[2]));
                out.write(String.format(Locale.US, "d %.4f\n", d[3]));
                if (material.textureIndex >= 0 && material.textureIndex < textureNames.size()) {
                    out.write("map_Kd " + stem + "_tex/" + textureNames.get(material.textureIndex) + "\n");
                }
                out.write("\n");
            }
        }
        return new Result("Assets/Imported/" + obj.getName(), firstTextureRelative);
    }

    private int readIndex(int size, boolean signed) throws IOException {
        if (signed) return readSigned(size);
        return readUnsigned(size);
    }

    private int readSigned(int size) throws IOException {
        switch (size) {
            case 1: return in.readByte();
            case 2: return in.readShort();
            case 4: return in.readInt();
            default: throw new IOException("不支持的索引宽度 " + size);
        }
    }

    private int readUnsigned(int size) throws IOException {
        switch (size) {
            case 1: return in.readUnsignedByte();
            case 2: return in.readUnsignedShort();
            case 4: return in.readInt();
            default: throw new IOException("不支持的索引宽度 " + size);
        }
    }

    private String readString() throws IOException {
        int length = readInt();
        if (length < 0 || length > 16 * 1024 * 1024) throw new IOException("PMX 字符串长度异常");
        byte[] data = new byte[length];
        in.readFully(data);
        return new String(data, textCharset);
    }

    private int readU8() throws IOException { return in.readUnsignedByte(); }
    private float readFloat() throws IOException { return Float.intBitsToFloat(readIntLE()); }
    private int readInt() throws IOException { return readIntLE(); }
    private int readIntLE() throws IOException {
        int b0 = in.readUnsignedByte();
        int b1 = in.readUnsignedByte();
        int b2 = in.readUnsignedByte();
        int b3 = in.readUnsignedByte();
        return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
    }
    private void skip(int count) throws IOException {
        while (count > 0) {
            int skipped = in.skipBytes(count);
            if (skipped <= 0) throw new IOException("PMX 读取越界");
            count -= skipped;
        }
    }
}
