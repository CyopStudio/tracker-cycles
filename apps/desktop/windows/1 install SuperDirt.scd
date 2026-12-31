// Installs SuperDirt and its samples (needs Git: see README.txt).
// Click inside the line below and press Ctrl+Enter. It takes a few minutes. It is
// done when the "Welcome to SuperCollider" text comes a second time.

Quarks.checkForUpdates({ Quarks.install("SuperDirt", "v1.7.4"); thisProcess.recompile() })
