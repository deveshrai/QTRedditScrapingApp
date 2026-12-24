// The Reddit API key this build was made with, if any. It comes from the git-ignored
// reddit_credentials.pri, or the REDDIT_CLIENT_ID / REDDIT_CLIENT_SECRET environment variables.
#pragma once

#include <QString>

QString builtinClientId();
QString builtinClientSecret();
