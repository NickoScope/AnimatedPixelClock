// The agent's long memory: notes, one JSON object a line, as they lie on the SD card. No Arduino here.
//   {"id":1001,"d":"2026-12-26","t":"люди","x":"Nikolay has a cat"}
// Not all of them go with a question: those that share its words, those about people and the owner's own rules,
// and the newest, while there is room. The rest is found by words.
#pragma once
#include "orc_json.h"
#include "orc_mem.h"

namespace orc {
enum { NOTE_MAX = 400, NOTE_TOPIC_MAX = 24, NOTES_BYTES = 512 * 1024, NOTE_FIRST_ID = 1001 };

class Notes {
public:
    typedef void *(*Resize)(void *, size_t);      // like realloc; 0 bytes: free
    explicit Notes(Resize r) : resize_(r) {}
    ~Notes() { resize_(p_, 0); }
    bool load(const char *p, size_t n);           // what is not a note is left out
    const char *data() const { return p_ ? p_ : ""; }
    size_t size() const { return n_; }
    int count() const { return count_; }
    enum class Add : uint8_t { Ok, Duplicate, Full, Bad, Memory };
    // The line to append to the file is the last one of data(), from lineAt on.
    Add add(MemPool &pool, const char *topic, const char *text, const char *date, uint16_t &id, size_t &lineAt);
    bool forget(uint16_t id);
    void select(MemPool &pool, const char *question, Buf &out, size_t limit) const;     // a JSON array
    // Lines of any text that share words with the query, best first; how many.
    static int find(MemPool &pool, const char *text, size_t n, const char *query, Buf &out, size_t limit);
private:
    bool grow(size_t to);
    Resize resize_; char *p_ = nullptr; size_t n_ = 0, cap_ = 0; int count_ = 0; uint16_t last_ = NOTE_FIRST_ID - 1;
};

// As the tools see it. The answers are words for Claude; false: it did not work.
struct Notebook {
    virtual void brief(Buf &out) = 0;             // what goes with the question, a JSON array
    virtual bool save(const char *topic, const char *text, Buf &out, uint32_t ms) = 0;
    virtual bool forget(int id, Buf &out, uint32_t ms) = 0;
    virtual bool find(const char *query, Buf &out, uint32_t ms) = 0;
    virtual bool ready() = 0;                     // there is a card
protected:
    ~Notebook() {}
};
extern Notebook *g_notebook;
}  // namespace orc
