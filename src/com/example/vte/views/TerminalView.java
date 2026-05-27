package com.example.vte.views;

import org.eclipse.swt.SWT;
import org.eclipse.swt.widgets.Composite;
import org.eclipse.ui.part.ViewPart;

import com.example.vte.VteTerminalWidget;

/**
 * Eclipse view that embeds a VTE terminal.
 * <p>
 * Registered via {@code plugin.xml} with id {@code com.example.vte.views.TerminalView}.
 */
public class TerminalView extends ViewPart {

    public static final String ID = "com.example.vte.views.TerminalView";

    private VteTerminalWidget terminal;

    @Override
    public void createPartControl(Composite parent) {
        terminal = new VteTerminalWidget(parent, SWT.NONE);

        // Spawn the shell after the UI is fully laid out
        getSite().getShell().getDisplay().asyncExec(() -> {
            if (terminal != null && !terminal.isDisposed()) {
                terminal.openTerminal();
            }
        });
    }

    @Override
    public void setFocus() {
        if (terminal != null && !terminal.isDisposed()) {
            terminal.setFocus();
        }
    }

    @Override
    public void dispose() {
        terminal = null;
        super.dispose();
    }
}
