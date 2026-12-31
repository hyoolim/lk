#ifndef MADI_UI_HOST_H
#define MADI_UI_HOST_H

// Everything that a device needs to run an app. Call both from the same thread

// The root has the folders stdlib, playground and ui. The recording is saved as saved.gibo in the other folder, which
// has to be there already
void ui_start(const char *root, const char *folder);

// Does a command of playground/live.madi, such as "open \n" with a recording after it, or "do \n" with a step. Gives
// the lines that Madi printed, which are only there until the next call. The last line with a screen is what to show
const char *ui_send(const char *command);
#endif
