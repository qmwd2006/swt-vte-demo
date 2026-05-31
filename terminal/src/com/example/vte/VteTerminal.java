package com.example.vte;

import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

/**
 * JNI bindings for VTE (Virtual Terminal Emulator) widget.
 * <p>
 * Loads the native library from the classpath (within an Eclipse plug-in JAR
 * or standalone fat-JAR) by extracting it to a temporary directory.
 */
public final class VteTerminal {

    static {
        loadNativeLibrary();
    }

    private VteTerminal() {}

    private static void loadNativeLibrary() {
        // 1. Try java.library.path first (for dev/debug)
        try {
            System.loadLibrary("jni_vte");
            return;
        } catch (UnsatisfiedLinkError ignored) {
            // fall through
        }

        // 2. Try well-known paths in the classpath
        String[] candidates = {
            "/natives/linux/x86_64/libjni_vte.so",
            "/libjni_vte.so",
        };

        for (String path : candidates) {
            try (InputStream in = VteTerminal.class.getResourceAsStream(path)) {
                if (in == null) continue;

                Path tmp = Files.createTempFile("jni_vte_", ".so");
                tmp.toFile().deleteOnExit();
                Files.copy(in, tmp, StandardCopyOption.REPLACE_EXISTING);
                System.load(tmp.toAbsolutePath().toString());
                return;
            } catch (IOException e) {
                // try next candidate
            }
        }

        throw new UnsatisfiedLinkError(
            "Native library libjni_vte.so not found in classpath. " +
            "Ensure natives/linux/x86_64/libjni_vte.so is bundled in the JAR.");
    }

    /** Creates a VTE terminal as child of {@code parentGtkWidget}. */
    public static native long create(long parentGtkWidget);

    /** Spawns the default shell. */
    public static native void spawn(long terminalHandle);

    /** Resizes the terminal widget. */
    public static native void resize(long terminalHandle, int width, int height);

    /** Feeds data into the PTY. */
    public static native void feed(long terminalHandle, String data);

    /** Destroys the terminal. */
    public static native void destroy(long terminalHandle);
    /** Copies selected text to clipboard. */
    public static native void copy(long terminalHandle);

    /** Pastes clipboard content into the terminal. */
    public static native void paste(long terminalHandle);
}
