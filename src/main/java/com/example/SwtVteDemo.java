package com.example;

import org.eclipse.swt.SWT;
import org.eclipse.swt.layout.FillLayout;
import org.eclipse.swt.widgets.Composite;
import org.eclipse.swt.widgets.Display;
import org.eclipse.swt.widgets.Shell;

/**
 * SWT demo application embedding a VTE terminal via JNI.
 * <p>
 * Usage: run with {@code java -Djava.library.path=<dir> -jar ...}
 * or ensure {@code libjni_vte.so} is on {@code java.library.path}.
 */
public final class SwtVteDemo {

    private SwtVteDemo() {}

    public static void main(String[] args) {
        final Display display = new Display();
        final Shell shell = new Shell(display);
        shell.setText("SWT + VTE Terminal Demo");
        shell.setSize(900, 600);
        shell.setLayout(new FillLayout());

        final Composite composite = new Composite(shell, SWT.NONE);
        composite.setLayout(new FillLayout());

        // The handle field in SWT Widget is public on GTK:
        // it holds the GtkWidget pointer for this Control.
        final long parentWidget = composite.handle;
        final long terminalHandle = VteTerminal.create(parentWidget);

        // Start a shell
        VteTerminal.spawn(terminalHandle);

        // Resize the terminal when the composite is resized
        composite.addListener(SWT.Resize, e -> {
            var size = composite.getSize();
            VteTerminal.resize(terminalHandle, size.x, size.y);
        });

        // Clean up on dispose
        composite.addListener(SWT.Dispose, e -> VteTerminal.destroy(terminalHandle));

        shell.open();
        while (!shell.isDisposed()) {
            if (!display.readAndDispatch()) {
                display.sleep();
            }
        }
        display.dispose();
    }
}
