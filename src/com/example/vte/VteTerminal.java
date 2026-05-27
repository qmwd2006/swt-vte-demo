package com.example.vte;

import java.io.IOException;
import java.io.InputStream;
import java.net.URL;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;

import org.eclipse.core.runtime.FileLocator;
import org.eclipse.core.runtime.Path;
import org.osgi.framework.FrameworkUtil;

/**
 * JNI bindings for VTE (Virtual Terminal Emulator) widget.
 * <p>
 * Loads the native library from the Eclipse bundle classpath
 * ({@code natives/linux/x86_64/libjni_vte.so}) by extracting it
 * to a temporary directory at runtime.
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

        // 2. Locate the .so inside the OSGi bundle
        try {
            URL url = FileLocator.find(
                    FrameworkUtil.getBundle(VteTerminal.class),
                    new Path("natives/linux/x86_64/libjni_vte.so"),
                    null);
            if (url == null) {
                throw new UnsatisfiedLinkError(
                    "Native library not found in bundle: natives/linux/x86_64/libjni_vte.so");
            }
            url = FileLocator.toFileURL(url);

            Path tmp = Files.createTempFile("jni_vte_", ".so");
            tmp.toFile().deleteOnExit();

            try (InputStream in = url.openStream()) {
                Files.copy(in, tmp, StandardCopyOption.REPLACE_EXISTING);
            }

            System.load(tmp.toAbsolutePath().toString());
        } catch (IOException e) {
            throw new UnsatisfiedLinkError(
                "Failed to load native library: " + e.getMessage());
        }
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
}
