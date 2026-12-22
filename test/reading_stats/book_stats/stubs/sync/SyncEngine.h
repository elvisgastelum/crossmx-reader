// Host stub: the document id of a book path, set by the test.
#pragma once
#include <map>
#include <string>

namespace syncEngine {
inline std::map<std::string, std::string> documentIds;
inline std::string documentId(const std::string& bookPath) { return documentIds[bookPath]; }
}  // namespace syncEngine
