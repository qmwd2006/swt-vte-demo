package com.example;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

/**
 * JNI bindings for VTE (Virtual Terminal Emulator) widget.
 * <p>
 * Provides native methods to create, manage, and destroy a VTE terminal
 * widget that can be embedded into an SWT Composite.
 */
public final class VteTerminal {

    static {
        loadNativeLibrary("libjni_vte.so");
    }

    private VteTerminal() {}

    /**
     * Extracts a native library from the classpath (inside the JAR) to a
     * temporary directory and loads it.
     */
    private static void loadNativeLibrary(String libName) {
        try {
            // Try loading via java.library.path first (for development)
            System.loadLibrary(libName.replace("lib", "").replace(".so", ""));
            return;
        } catch (UnsatisfiedLinkError ignored) {
            // Not on library path — extract from JAR
        }

        try {
            Path tmpDir = Files.createTempDirectory("jni_vte_");
            tmpDir.toFile().deleteOnExit();

            Path tmpFile = tmpDir.resolve(libName);

            try (InputStream in = VteTerminal.class.getResourceAsStream("/" + libName)) {
                if (in == null) {
                    throw new UnsatisfiedLinkError(
                            "Native library " + libName + " not found in classpath");
                }
                Files.copy(in, tmpFile, StandardCopyOption.REPLACE_EXISTING);
            }

            tmpFile.toFile().deleteOnExit();
            System.load(tmpFile.toAbsolutePath().toString());
        } catch (IOException e) {
            throw new UnsatisfiedLinkError(
                    "Failed to extract native library " + libName + ": " + e.getMessage());
        }
    }

    /**
     * Creates a VTE terminal widget as a child of the given GtkWidget.
     *
     * @param parentGtkWidget pointer to the parent GtkWidget (e.g. Composite.handle)
     * @return opaque handle to the native terminal instance (VteTerminal pointer)
     */
    public static native long create(long parentGtkWidget);

    /**
     * Spawns the default shell (e.g. /bin/bash) in the terminal.
     *
     * @param terminalHandle handle returned by {@link #create(long)}
     */
    public static native void spawn(long terminalHandle);

    /**
     * Resizes the terminal widget to the given pixel dimensions.
     *
     * @param terminalHandle handle returned by {@link #create(long)}
     * @param width          new width in pixels
     * @param height         new height in pixels
     */
    public static native void resize(long terminalHandle, int width, int height);

    /**
     * Feeds a string directly into the terminal's PTY (as if typed).
     *
     * @param terminalHandle handle returned by {@link #create(long)}
     * @param data           string to feed (UTF-8 encoded internally)
     */
    public static native void feed(long terminalHandle, String data);

    /**
     * Destroys the terminal, killing any child process and freeing resources.
     *
     * @param terminalHandle handle returned by {@link #create(long)}
     */
    public static native void destroy(long terminalHandle);
}
