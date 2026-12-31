// What Kotlin calls, see ../../../../../host.h. Texts are bytes, since Java has its own way to write some letters
#include "host.h"
#include <jni.h>
#include <stdlib.h>
#include <string.h>

static char *text_from(JNIEnv *env, jbyteArray bytes) {
    jsize length = (*env)->GetArrayLength(env, bytes);
    char *text = malloc(length + 1);

    (*env)->GetByteArrayRegion(env, bytes, 0, length, (jbyte *)text);
    text[length] = '\0';
    return text;
}

JNIEXPORT void JNICALL Java_io_github_hyoolim_madi_Host_start(JNIEnv *env,
                                                              jobject self,
                                                              jbyteArray root,
                                                              jbyteArray folder) {
    char *root_text = text_from(env, root), *folder_text = text_from(env, folder);

    (void)self;
    ui_start(root_text, folder_text);
    free(root_text);
    free(folder_text);
}

JNIEXPORT jbyteArray JNICALL Java_io_github_hyoolim_madi_Host_send(JNIEnv *env, jobject self, jbyteArray command) {
    char *text = text_from(env, command);
    const char *answer = ui_send(text);
    jsize length = (jsize)strlen(answer);
    jbyteArray bytes = (*env)->NewByteArray(env, length);

    (void)self;

    if (bytes != NULL)
        (*env)->SetByteArrayRegion(env, bytes, 0, length, (const jbyte *)answer);

    free(text);
    return bytes;
}
