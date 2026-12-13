package com.hxengine.editor;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Movie;
import android.graphics.PorterDuff;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

/** Converts a GIF into frame_00001.bmp ... for the engine's 2D sequence player. */
public final class GifImporter {
    public static final class Result {
        public final String directory;
        public final int frames;
        Result(String directory, int frames) {
            this.directory = directory;
            this.frames = frames;
        }
    }

    private GifImporter() {}

    public static Result convert(File gif, File projectRoot) throws IOException {
        Movie movie = Movie.decodeFile(gif.getAbsolutePath());
        if (movie == null) throw new IOException("无法解码 GIF");
        int duration = Math.max(1, movie.duration());
        int fps = 12;
        int frames = Math.max(1, Math.min(300, (int) Math.ceil(duration / 1000.0 * fps)));
        int width = Math.max(1, movie.width());
        int height = Math.max(1, movie.height());
        String stem = gif.getName().replaceFirst("(?i)\\.gif$", "");
        File directory = new File(projectRoot, "Assets/Images/" + stem + "_frames");
        if (!directory.exists()) directory.mkdirs();
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        int[] pixels = new int[width * height];
        for (int i = 0; i < frames; ++i) {
            canvas.drawColor(Color.TRANSPARENT, PorterDuff.Mode.CLEAR);
            int time = Math.min(duration - 1, i * 1000 / fps);
            movie.setTime(time);
            movie.draw(canvas, 0, 0);
            bitmap.getPixels(pixels, 0, width, 0, 0, width, height);
            writeBmp(new File(directory, String.format("frame_%05d.bmp", i + 1)), width, height, pixels);
        }
        bitmap.recycle();
        return new Result("Assets/Images/" + stem + "_frames", frames);
    }

    private static void writeBmp(File target, int width, int height, int[] pixels) throws IOException {
        int imageSize = width * height * 4;
        try (BufferedOutputStream out = new BufferedOutputStream(new FileOutputStream(target), 128 * 1024)) {
            out.write('B'); out.write('M');
            le32(out, 54 + imageSize);
            le16(out, 0); le16(out, 0);
            le32(out, 54);
            le32(out, 40);
            le32(out, width); le32(out, height);
            le16(out, 1); le16(out, 32);
            le32(out, 0);
            le32(out, imageSize);
            le32(out, 2835); le32(out, 2835);
            le32(out, 0); le32(out, 0);
            for (int y = height - 1; y >= 0; --y) {
                for (int x = 0; x < width; ++x) {
                    int argb = pixels[y * width + x];
                    out.write((argb) & 0xff);
                    out.write((argb >> 8) & 0xff);
                    out.write((argb >> 16) & 0xff);
                    out.write((argb >> 24) & 0xff);
                }
            }
        }
    }

    private static void le16(BufferedOutputStream out, int value) throws IOException {
        out.write(value & 0xff); out.write((value >> 8) & 0xff);
    }

    private static void le32(BufferedOutputStream out, int value) throws IOException {
        out.write(value & 0xff); out.write((value >> 8) & 0xff);
        out.write((value >> 16) & 0xff); out.write((value >> 24) & 0xff);
    }
}
