#ifndef SYSTEMTHEME_H
#define SYSTEMTHEME_H

/// \brief returns true when the operating system, or in the browser build the browser, asks applications for a light
/// look. Dark when the preference cannot be read. Windows reads the registry, Linux the GNOME colour scheme (which
/// KDE and the desktop portal mirror) and then GTK_THEME, macOS the global interface style, the browser
/// prefers-color-scheme.
bool systemPrefersLight();

#endif  // SYSTEMTHEME_H
