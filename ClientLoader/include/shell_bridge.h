#pragma once

// Runs the terminal transport host in the token context of this process.
// The parent client owns prompt framing and task state; this process only
// relays bytes between inherited standard handles and a private ConPTY.
int RunShellBridge();
