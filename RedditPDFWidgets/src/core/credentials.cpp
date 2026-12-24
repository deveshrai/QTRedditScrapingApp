#include "credentials.h"

#ifndef REDDIT_CLIENT_ID
#define REDDIT_CLIENT_ID ""
#define REDDIT_CLIENT_SECRET ""
#endif

// Fixed-size and marked, so that tools/embed_key.py can also put a key into a finished build
// made on a machine that must not have it (CI). A value that is only its marker is no key.
extern const char redditIdSlot[96];
extern const char redditSecretSlot[96];
const char redditIdSlot[96] = "@@REDDIT-ID@@" REDDIT_CLIENT_ID;
const char redditSecretSlot[96] = "@@REDDIT-SECRET@@" REDDIT_CLIENT_SECRET;

static QString read(const char *slot, int marker)
{
    // Read at run time: the optimiser must not copy the value it sees while compiling.
    const char *volatile p = slot;
    return QString::fromLatin1(p + marker);
}

QString builtinClientId()
{
    return read(redditIdSlot, 13);
}

QString builtinClientSecret()
{
    return read(redditSecretSlot, 17);
}
