#pragma once
#ifdef BOARD_TDISPLAY_S3

// "Chispa" dashboard: an animated mascot plus gradient usage bars. Replaces the
// stock dashboard on the T-Display S3. The PC feeds it the data the device
// cannot know by itself (model, prompt cache, context, sessions) over USB
// serial, one JSON line per second — see companion/chispa.py.

void buddyBegin();  // open the serial link; call once in setup()
void buddyPoll();   // read the PC link; call every loop
void buddyDraw();   // render and push one frame
void buddyTick();   // animation beat (~20 fps) while the dashboard is current

#endif
