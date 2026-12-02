#include "test/regex.h"

namespace vsebuild
{

namespace
{

enum Op : vse::u8
{
    kChar,
    kAny,
    kClass,
    kSplit,
    kJmp,
    kBol,
    kEol,
    kMatch,
};

}  // namespace

// The syntax tree of a pattern (named, not anonymous: the compiler class that holds it has external linkage).
namespace regex_detail
{

enum class NodeKind : vse::u8
{
    Empty,
    Char,
    Any,
    Class,
    Bol,
    Eol,
    Cat,
    Alt,
    Star,
    Plus,
    Quest,
};

struct Node
{
    NodeKind kind = NodeKind::Empty;
    char c = 0;
    vse::u32 a = 0;  // a child, or the class
    vse::u32 b = 0;  // the second child
};

}  // namespace regex_detail

using regex_detail::Node;
using regex_detail::NodeKind;

/// Parses a pattern into a tree and writes the program of the tree.
class RegexCompiler
{
public:
    RegexCompiler(Regex* regex, vse::StringView pattern) : regex_(regex), pattern_(pattern) {}

    bool Run(Text* error)
    {
        const vse::u32 root = ParseAlt();
        if (error_.Length() == 0 && pos_ < pattern_.Length())
        {
            error_ = MakeText("unbalanced ')'");
        }
        if (error_.Length() > 0)
        {
            *error = MakeText(error_.View());
            return false;
        }
        Generate(root);
        Emit(kMatch, 0, 0, 0);
        return true;
    }

private:
    vse::u32 Add(NodeKind kind, char c, vse::u32 a, vse::u32 b)
    {
        nodes_.Push(Node{kind, c, a, b});
        return static_cast<vse::u32>(nodes_.Size() - 1);
    }

    vse::u32 ParseAlt()
    {
        vse::u32 left = ParseCat();
        while (error_.Length() == 0 && pos_ < pattern_.Length() && pattern_[pos_] == '|')
        {
            ++pos_;
            const vse::u32 right = ParseCat();
            left = Add(NodeKind::Alt, 0, left, right);
        }
        return left;
    }

    vse::u32 ParseCat()
    {
        vse::u32 left = Add(NodeKind::Empty, 0, 0, 0);
        while (error_.Length() == 0 && pos_ < pattern_.Length() && pattern_[pos_] != '|' && pattern_[pos_] != ')')
        {
            const vse::u32 next = ParseRepeat();
            left = Add(NodeKind::Cat, 0, left, next);
        }
        return left;
    }

    vse::u32 ParseRepeat()
    {
        vse::u32 atom = ParseAtom();
        while (error_.Length() == 0 && pos_ < pattern_.Length() &&
               (pattern_[pos_] == '*' || pattern_[pos_] == '+' || pattern_[pos_] == '?'))
        {
            const char c = pattern_[pos_++];
            atom = Add(c == '*' ? NodeKind::Star : c == '+' ? NodeKind::Plus : NodeKind::Quest, 0, atom, 0);
        }
        return atom;
    }

    vse::u32 ParseAtom()
    {
        const char c = pattern_[pos_++];
        switch (c)
        {
        case '(':
        {
            const vse::u32 inner = ParseAlt();
            if (error_.Length() == 0 && (pos_ >= pattern_.Length() || pattern_[pos_] != ')'))
            {
                error_ = MakeText("unbalanced '('");
            }
            ++pos_;
            return inner;
        }
        case '[': return ParseClass();
        case '.': return Add(NodeKind::Any, 0, 0, 0);
        case '^': return Add(NodeKind::Bol, 0, 0, 0);
        case '$': return Add(NodeKind::Eol, 0, 0, 0);
        case '*':
        case '+':
        case '?': error_ = MakeText("a repeat with nothing before it"); return 0;
        case '\\':
            if (pos_ >= pattern_.Length())
            {
                error_ = MakeText("a backslash at the end");
                return 0;
            }
            return Add(NodeKind::Char, pattern_[pos_++], 0, 0);
        default: return Add(NodeKind::Char, c, 0, 0);
        }
    }

    vse::u32 ParseClass()
    {
        Regex::CharClass cls;
        if (pos_ < pattern_.Length() && pattern_[pos_] == '^')
        {
            cls.negated = true;
            ++pos_;
        }
        bool first = true;
        for (;;)
        {
            if (pos_ >= pattern_.Length())
            {
                error_ = MakeText("unbalanced '['");
                return 0;
            }
            char lo = pattern_[pos_++];
            if (lo == ']' && !first)
            {
                break;
            }
            first = false;
            char hi = lo;
            if (pos_ + 1 < pattern_.Length() && pattern_[pos_] == '-' && pattern_[pos_ + 1] != ']')
            {
                hi = pattern_[pos_ + 1];
                pos_ += 2;
            }
            cls.from.Push(lo);
            cls.to.Push(hi);
        }
        regex_->classes_.Push(vse::Move(cls));
        return Add(NodeKind::Class, 0, static_cast<vse::u32>(regex_->classes_.Size() - 1), 0);
    }

    vse::u32 Emit(vse::u8 op, char c, vse::u32 x, vse::u32 y)
    {
        regex_->program_.Push(Regex::Inst{op, c, x, y});
        return static_cast<vse::u32>(regex_->program_.Size() - 1);
    }

    vse::u32 Here() const { return static_cast<vse::u32>(regex_->program_.Size()); }

    void Generate(vse::u32 index)
    {
        const Node n = nodes_[index];
        switch (n.kind)
        {
        case NodeKind::Empty: break;
        case NodeKind::Char: Emit(kChar, n.c, 0, 0); break;
        case NodeKind::Any: Emit(kAny, 0, 0, 0); break;
        case NodeKind::Class: Emit(kClass, 0, n.a, 0); break;
        case NodeKind::Bol: Emit(kBol, 0, 0, 0); break;
        case NodeKind::Eol: Emit(kEol, 0, 0, 0); break;
        case NodeKind::Cat:
            Generate(n.a);
            Generate(n.b);
            break;
        case NodeKind::Alt:
        {
            const vse::u32 split = Emit(kSplit, 0, 0, 0);
            regex_->program_[split].x = Here();
            Generate(n.a);
            const vse::u32 jump = Emit(kJmp, 0, 0, 0);
            regex_->program_[split].y = Here();
            Generate(n.b);
            regex_->program_[jump].x = Here();
            break;
        }
        case NodeKind::Star:
        {
            const vse::u32 split = Emit(kSplit, 0, 0, 0);
            regex_->program_[split].x = Here();
            Generate(n.a);
            Emit(kJmp, 0, split, 0);
            regex_->program_[split].y = Here();
            break;
        }
        case NodeKind::Plus:
        {
            const vse::u32 start = Here();
            Generate(n.a);
            Emit(kSplit, 0, start, Here() + 1);
            break;
        }
        case NodeKind::Quest:
        {
            const vse::u32 split = Emit(kSplit, 0, 0, 0);
            regex_->program_[split].x = Here();
            Generate(n.a);
            regex_->program_[split].y = Here();
            break;
        }
        }
    }

    Regex* regex_;
    vse::StringView pattern_;
    vse::usize pos_ = 0;
    Text error_ = MakeText("");
    List<Node> nodes_;
};

bool Regex::Compile(vse::StringView pattern, Text* error)
{
    program_ = List<Inst>();
    classes_ = List<CharClass>();
    RegexCompiler compiler(this, pattern);
    return compiler.Run(error);
}

namespace
{

// The states reached from `pc` without reading a character, added once per step (`seen` holds the step's number).
struct Threads
{
    List<vse::u32> pcs;
    List<vse::u32> seen;
    vse::u32 step = 0;
};

}  // namespace

bool Regex::Search(vse::StringView text) const
{
    if (program_.Size() == 0)
    {
        return false;
    }
    const vse::usize count = program_.Size();
    Threads current;
    Threads next;
    current.seen.Resize(count);
    next.seen.Resize(count);
    // Adds a state and everything it reaches by an empty move; true when the match state is reached.
    struct Adder
    {
        const Regex* self;
        vse::StringView text;
        bool Add(Threads* set, vse::u32 pc, vse::usize pos) const
        {
            if (set->seen[pc] == set->step)
            {
                return false;
            }
            set->seen[pc] = set->step;
            const Inst& in = self->program_[pc];
            switch (in.op)
            {
            case kJmp: return Add(set, in.x, pos);
            case kSplit:
            {
                const bool a = Add(set, in.x, pos);
                const bool b = Add(set, in.y, pos);
                return a || b;
            }
            case kBol: return pos == 0 && Add(set, pc + 1, pos);
            case kEol: return pos == text.Length() && Add(set, pc + 1, pos);
            case kMatch: return true;
            default: set->pcs.Push(pc); return false;
            }
        }
    };
    const Adder adder{this, text};
    // For every start position, run the program over the rest of the text.
    for (vse::usize start = 0; start <= text.Length(); ++start)
    {
        current.pcs.Clear();
        ++current.step;
        if (adder.Add(&current, 0, start))
        {
            return true;
        }
        for (vse::usize pos = start;; ++pos)
        {
            if (current.pcs.Size() == 0 || pos >= text.Length())
            {
                break;
            }
            next.pcs.Clear();
            ++next.step;
            const char ch = text[pos];
            for (const vse::u32 pc : current.pcs)
            {
                const Inst& in = program_[pc];
                bool take = false;
                if (in.op == kChar)
                {
                    take = in.c == ch;
                }
                else if (in.op == kAny)
                {
                    take = true;
                }
                else if (in.op == kClass)
                {
                    const CharClass& cls = classes_[in.x];
                    bool inside = false;
                    for (vse::usize r = 0; r < cls.from.Size(); ++r)
                    {
                        inside = inside || (ch >= cls.from[r] && ch <= cls.to[r]);
                    }
                    take = inside != cls.negated;
                }
                if (take && adder.Add(&next, pc + 1, pos + 1))
                {
                    return true;
                }
            }
            vse::Swap(current.pcs, next.pcs);
            vse::Swap(current.seen, next.seen);
            vse::Swap(current.step, next.step);
        }
    }
    return false;
}

}  // namespace vsebuild
