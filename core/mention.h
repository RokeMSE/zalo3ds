// Mentions of group members in a message.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace zl {
constexpr const char* kEveryone = "-1";  // Zalo's id for @All

struct Mention {
    std::string id;
    size_t start, length;  // of "@Name" in the text, in UTF-16 units
};

struct MessageText {
    std::string text;
    std::vector<Mention> mentions;
};

// The message that the user writes. The system keyboard cannot show all Vietnamese
// letters, so a mention is "@Nguyen Van A" there. finish() puts the real name back.
class Draft {
public:
    std::string typed;

    void mention(const std::string& id, const std::string& name);  // adds it at the end
    void deleteLast();  // the last letter, or a whole mention
    MessageText finish(bool useTelex) const;

private:
    struct Person {
        std::string id, name, tag;  // tag: the text in `typed`, different for each person
    };

    const Person* personAt(size_t position) const;
    std::string newTag(const std::string& name) const;

    std::vector<Person> people_;
};
}  // namespace zl
