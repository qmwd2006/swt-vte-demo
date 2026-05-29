package com.example.vte;

import org.eclipse.swt.SWT;
import org.eclipse.swt.layout.FillLayout;
import org.eclipse.swt.widgets.Composite;

/**
 * An SWT {@link Composite} that embeds a VTE terminal emulator widget.
 * <p>
 * Usage:
 * <pre>
 * VteTerminalWidget terminal = new VteTerminalWidget(parent, SWT.NONE);
 * terminal.openTerminal();
 * </pre>
 */
public class VteTerminalWidget extends Composite {

    private long terminalHandle;

    /**
     * Constructs a new VTE terminal widget.
     *
     * @param parent the parent composite
     * @param style  SWT style bits
     */
    public VteTerminalWidget(Composite parent, int style) {
        super(parent, style);
        setLayout(new FillLayout());

        terminalHandle = VteTerminal.create(this.handle);

        // Re-layout the terminal when this composite is resized
        addListener(SWT.Resize, e -> {
            var size = getSize();
            if (terminalHandle != 0) {
                VteTerminal.resize(terminalHandle, size.x, size.y);
            }
        });

        // Clean up native resources
        addDisposeListener(e -> {
            if (terminalHandle != 0) {
                VteTerminal.destroy(terminalHandle);
                terminalHandle = 0;
            }
        });
    }

    /** Returns the opaque native terminal handle. */
    public long getTerminalHandle() {
        return terminalHandle;
    }

    /**
     * Opens the terminal by spawning the user's default shell.
     * <p>
     * Must be called from the UI thread after the widget is visible.
     * Safe to call from within {@code Display.asyncExec}.
     */
    public void openTerminal() {
        if (terminalHandle != 0) {
            VteTerminal.spawn(terminalHandle);
        }
    }

    /**
     * Feeds text directly into the terminal's PTY.
     *
     * @param text the text to send (e.g. a command string)
     */
    public void sendText(String text) {
        if (terminalHandle != 0) {
            VteTerminal.feed(terminalHandle, text);
        }
    }
}
