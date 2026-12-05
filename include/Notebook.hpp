#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace hackathon {

struct NoteEntry {
    std::string id;
    std::string title;
    std::string content;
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
    [[nodiscard]] std::size_t totalCatalogCount() const { return catalog_.size(); }

private:
    std::vector<NoteEntry> catalog_;
    std::vector<std::string> collectedIds_;
    std::vector<std::string> readIds_;
};

} // namespace hackathon
