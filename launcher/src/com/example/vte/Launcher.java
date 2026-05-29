package com.example.vte;

import org.eclipse.swt.SWT;
import org.eclipse.swt.layout.FillLayout;
import org.eclipse.swt.widgets.Display;
import org.eclipse.swt.widgets.Shell;

/**
 * Standalone launcher for the VTE terminal.
 * <p>
 * Build with {@code mvn package} and run:
 * <pre>java -jar launcher/target/com.example.vte.launcher-1.0.0-SNAPSHOT.jar</pre>
 */
public final class Launcher {

    private Launcher() {}

    public static void main(String[] args) {
        Display display = new Display();
        Shell shell = new Shell(display);
        shell.setText("VTE Terminal");
        shell.setSize(900, 600);
        shell.setLayout(new FillLayout());

        VteTerminalWidget terminal = new VteTerminalWidget(shell, SWT.NONE);
        terminal.openTerminal();

        shell.open();
        while (!shell.isDisposed()) {
            if (!display.readAndDispatch()) {
                display.sleep();
            }
        }
        display.dispose();
    }
}
