# Third-party notices

The vendored headers in vendor/ come from the inMusic MPC Plugin Builder SDK at commit c2a720c87dd68cec2d95fe0382099f9b279c3707. They are MIT-licensed. The unmodified license is in vendor/LICENSE and accompanies the binary. SinWarp locally patches mpc_plugin.h to call its extra-state hook for zero-length legacy payloads and to suppress live parameter callbacks during parameter restore.

Source: https://github.com/inmusic-software/mpc-plugin-builder-sdk/tree/c2a720c87dd68cec2d95fe0382099f9b279c3707

Build tool: Zig 0.17.1, using its bundled C++ runtime and compiler runtime. No additional DSP dependencies are vendored.
