#include "Notebook.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace hackathon {

namespace {

std::string trim(const std::string& input) {
    const auto first = input.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = input.find_last_not_of(" \t\r\n");
    return input.substr(first, last - first + 1);
}

std::string stripCr(std::string line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    return line;
}

} // namespace

bool Notebook::loadCatalog(const std::filesystem::path& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) {
        buildFallbackCatalog();
        return false;
    }

    catalog_.clear();
    NoteEntry current{};
    bool inDocument = false;

    std::string rawLine;
    while (std::getline(file, rawLine)) {
        rawLine = stripCr(std::move(rawLine));
        const std::string trimmed = trim(rawLine);

        if (!inDocument) {
            if (trimmed.empty() || trimmed[0] == '#') {
                continue;
            }
            std::istringstream iss(trimmed);
            std::string kw;
            iss >> kw;
            if (kw == "note_begin" || kw == "poster_begin") {
                current = NoteEntry{};
                current.kind = (kw == "poster_begin") ? DocumentKind::Poster
                                                      : DocumentKind::Note;
                iss >> current.id;
                inDocument = !current.id.empty();
            }
            continue;
        }

        if (trimmed == "note_end" || trimmed == "poster_end") {
            if (!current.id.empty()) {
                catalog_.push_back(std::move(current));
            }
            inDocument = false;
            continue;
        }

        if (current.title.empty() && trimmed.rfind("title ", 0) == 0) {
            current.title = trim(trimmed.substr(6));
            continue;
        }

        if (!current.content.empty()) {
            current.content += '\n';
        }
        current.content += rawLine;
    }

    if (catalog_.empty()) {
        buildFallbackCatalog();
        return false;
    }

    return true;
}

void Notebook::buildFallbackCatalog() {
    catalog_.clear();
    catalog_.push_back(NoteEntry{
        "note_01",
        "Dziennik Dyzurny #01",
        "Na polnoc od Skrzydla Przyjec znajduje sie Azyl Stroza.\n"
        "Stoi tam stara Skrzynia oraz Oltarz Hexow.\n"
        "Pamietaj: kazdy dar Oltarza odbiera czesc Twoich zmyslow na zawsze.",
    });
}

void Notebook::resetCollected() {
    collectedIds_.clear();
    readIds_.clear();
}

bool Notebook::collectNote(const std::string& noteId) {
    const NoteEntry* entry = findNote(noteId);
    // Posters are inspectable but never become Notebook entries.
    if (entry == nullptr || entry->kind != DocumentKind::Note || isCollected(noteId)) {
        return false;
    }
    collectedIds_.push_back(noteId);
    return true;
}

std::size_t Notebook::totalCatalogCount() const {
    return static_cast<std::size_t>(std::count_if(
        catalog_.begin(),
        catalog_.end(),
        [](const NoteEntry& entry) { return entry.kind == DocumentKind::Note; }));
}

void Notebook::markRead(const std::string& noteId) {
    if (!isCollected(noteId) || isRead(noteId)) {
        return;
    }
    readIds_.push_back(noteId);
}

bool Notebook::isCollected(const std::string& noteId) const {
    return std::find(collectedIds_.begin(), collectedIds_.end(), noteId) !=
           collectedIds_.end();
}

bool Notebook::isRead(const std::string& noteId) const {
    return std::find(readIds_.begin(), readIds_.end(), noteId) != readIds_.end();
}

const NoteEntry* Notebook::findNote(const std::string& noteId) const {
    for (const auto& entry : catalog_) {
        if (entry.id == noteId) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace hackathon
