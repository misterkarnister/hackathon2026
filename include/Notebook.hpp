#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace hackathon {

enum class DocumentKind : std::uint8_t {
    Note = 0,
    Poster,
};

struct NoteEntry {
    std::string id;
    std::string title;
    std::string content;

    // Posters/wall inscriptions are parsed into the same catalog so they can
    // be inspected, but only Note entries are collected in the Notebook.
    DocumentKind kind = DocumentKind::Note;
};

class Notebook {
public:
    Notebook() = default;

    bool loadCatalog(const std::filesystem::path& filePath);
    void buildFallbackCatalog();
    void resetCollected();

    bool collectNote(const std::string& noteId);
    void markRead(const std::string& noteId);
    [[nodiscard]] bool isCollected(const std::string& noteId) const;
    [[nodiscard]] bool isRead(const std::string& noteId) const;
    [[nodiscard]] const NoteEntry* findNote(const std::string& noteId) const;

    [[nodiscard]] const std::vector<std::string>& collectedIds() const {
        return collectedIds_;
    }
    // Only collectible notes count toward the Notebook progress; posters and
    // wall inscriptions live in the catalog for inspection but are not listed.
    [[nodiscard]] std::size_t totalCatalogCount() const;

private:
    std::vector<NoteEntry> catalog_;
    std::vector<std::string> collectedIds_;
    std::vector<std::string> readIds_;
};

} // namespace hackathon
