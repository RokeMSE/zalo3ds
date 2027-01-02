#include "mention.h"

#include <algorithm>
#include <cctype>

#include "telex.h"
#include "util.h"

namespace zl {
static size_t utf16Length(const std::string& s) {
    size_t length = 0;
    for (size_t i = 0; i < s.size();) {
        unsigned codepoint;
        i = nextCodepoint(s, i, codepoint);
        length += codepoint > 0xffff ? 2 : 1;
    }
    return length;
}

static bool isPartOfWord(char c) {
    const auto byte = (unsigned char)c;
    return byte >= 0x80 || isalnum(byte);
}

std::string Draft::newTag(const std::string& name) const {
    const std::string plain = plainLetters(name);
    const std::string first = "@" + (plain.empty() ? "member" : plain);
    const auto used = [&](const std::string& tag) {
        return std::any_of(people_.begin(), people_.end(), [&](auto& p) { return p.tag == tag; });
    };
    std::string tag = first;
    for (int number = 2; used(tag); number++)
        tag = first + " " + std::to_string(number);
    return tag;
}

void Draft::mention(const std::string& id, const std::string& name) {
    // Forget the people that the user has deleted from the text.
    const auto deleted = [&](const Person& p) { return typed.find(p.tag) == std::string::npos; };
    people_.erase(std::remove_if(people_.begin(), people_.end(), deleted), people_.end());

    auto person = std::find_if(people_.begin(), people_.end(), [&](auto& p) { return p.id == id; });
    if (person == people_.end()) person = people_.insert(person, {id, name, newTag(name)});
    if (!typed.empty() && typed.back() != ' ' && typed.back() != '\n') typed += ' ';
    typed += person->tag + " ";
}

// The person whose tag starts here. "@An Binh" is not a mention of "@An" if both are known,
// and "@Anna" never is.
const Draft::Person* Draft::personAt(size_t position) const {
    const Person* best = nullptr;
    for (auto& person : people_) {
        const std::string& tag = person.tag;
        if (typed.compare(position, tag.size(), tag) != 0) continue;
        const size_t end = position + tag.size();
        if (end < typed.size() && isPartOfWord(typed[end])) continue;
        if (!best || tag.size() > best->tag.size()) best = &person;
    }
    return best;
}

void Draft::deleteLast() {
    for (size_t at = typed.find('@'); at != std::string::npos; at = typed.find('@', at + 1)) {
        const Person* person = personAt(at);
        if (!person || at + person->tag.size() != typed.size()) continue;
        typed.resize(at);
        return;
    }
    const auto isInsideLetter = [](char c) { return ((unsigned char)c & 0xc0) == 0x80; };  // UTF-8
    while (!typed.empty() && isInsideLetter(typed.back()))
        typed.pop_back();
    if (!typed.empty()) typed.pop_back();
}

MessageText Draft::finish(bool useTelex) const {
    MessageText message;
    size_t done = 0;
    const auto addTyped = [&](size_t end) {
        const std::string part = typed.substr(done, end - done);
        message.text += useTelex ? telex(part) : part;
    };
    for (size_t at = typed.find('@'); at != std::string::npos; at = typed.find('@', at + 1)) {
        const Person* person = personAt(at);
        if (!person) continue;
        addTyped(at);
        const std::string shown = "@" + person->name;
        message.mentions.push_back({person->id, utf16Length(message.text), utf16Length(shown)});
        message.text += shown;
        done = at + person->tag.size();
    }
    addTyped(typed.size());
    return message;
}
}  // namespace zl
