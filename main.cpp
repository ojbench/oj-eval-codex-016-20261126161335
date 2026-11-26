#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <string>
#include <unordered_map>
#include <unistd.h>
#include <vector>

constexpr int MAX = 52, MIN = 26;
struct Key {
    char name[65]{};
    int value = 0;
};
bool operator<(const Key &a, const Key &b) {
    int c = std::strcmp(a.name, b.name);
    return c < 0 || (c == 0 && a.value < b.value);
}
bool equal(const Key &a, const Key &b) {
    return a.value == b.value && std::strcmp(a.name, b.name) == 0;
}
struct Node {
    int n = 0, leaf = 1, next = -1;
    Key keys[MAX + 1]{};
    int child[MAX + 2]{};
};
static_assert(sizeof(Node) <= 4096);
struct Header { int magic = 2697, root = 0, count = 0, free = -1; };

class Storage {
    static constexpr int CACHE = 8192;
    struct Slot { Node node; int id = -1, prev = -1, next = -1; bool dirty = false; };
    int fd, head = -1, tail = -1, used = 0;
    std::vector<Slot> slots;
    std::unordered_map<int, int> lookup;
    off_t offset(int id) { return 4096 + static_cast<off_t>(id) * 4096; }
    void flush(int s) {
        if (slots[s].dirty) {
            if (pwrite(fd, &slots[s].node, sizeof(Node), offset(slots[s].id)) != sizeof(Node)) std::abort();
            slots[s].dirty = false;
        }
    }
    int access(int id, bool read) {
        auto it = lookup.find(id);
        int s;
        if (it != lookup.end()) {
            s = it->second;
            int p = slots[s].prev, q = slots[s].next;
            if (p != -1) slots[p].next = q; else head = q;
            if (q != -1) slots[q].prev = p; else tail = p;
        } else {
            if (used < CACHE) s = used++;
            else {
                s = tail;
                flush(s);
                lookup.erase(slots[s].id);
                tail = slots[s].prev;
                if (tail != -1) slots[tail].next = -1; else head = -1;
            }
            slots[s].id = id;
            slots[s].dirty = false;
            lookup[id] = s;
            if (read && pread(fd, &slots[s].node, sizeof(Node), offset(id)) != sizeof(Node)) std::abort();
        }
        slots[s].prev = -1;
        slots[s].next = head;
        if (head != -1) slots[head].prev = s; else tail = s;
        head = s;
        return s;
    }
public:
    Header header;
    Storage() : slots(CACHE) {
        lookup.reserve(CACHE * 2);
        fd = open("storage.db", O_RDWR | O_CREAT, 0600);
        if (fd < 0) std::abort();
        auto bytes = pread(fd, &header, sizeof(header), 0);
        if (bytes == 0) header.root = allocate(Node{});
        else if (bytes != sizeof(header) || header.magic != 2697) std::abort();
    }
    ~Storage() {
        for (int s = 0; s < used; ++s) flush(s);
        if (pwrite(fd, &header, sizeof(header), 0) != sizeof(header)) std::abort();
        close(fd);
    }
    Node get(int id) { return slots[access(id, true)].node; }
    void put(int id, const Node &node) {
        int s = access(id, false);
        slots[s].node = node;
        slots[s].dirty = true;
    }
    int allocate(const Node &node) {
        int id;
        if (header.free == -1) id = header.count++;
        else { id = header.free; header.free = get(id).next; }
        put(id, node);
        return id;
    }
    void release(int id) {
        Node node;
        node.next = header.free;
        header.free = id;
        put(id, node);
    }
};

class BPlusTree {
    Storage disk;
    int position(const Node &node, const Key &key) {
        return std::upper_bound(node.keys, node.keys + node.n, key) - node.keys;
    }
    int insert(int id, const Key &key, Key &pivot) {
        Node node = disk.get(id);
        if (node.leaf) {
            int p = std::lower_bound(node.keys, node.keys + node.n, key) - node.keys;
            if (p < node.n && equal(node.keys[p], key)) return -1;
            for (int j = node.n; j > p; --j) node.keys[j] = node.keys[j - 1];
            node.keys[p] = key;
            ++node.n;
        } else {
            int p = position(node, key);
            Key middle;
            int right = insert(node.child[p], key, middle);
            if (right == -1) return -1;
            for (int j = node.n; j > p; --j) node.keys[j] = node.keys[j - 1];
            for (int j = node.n + 1; j > p + 1; --j) node.child[j] = node.child[j - 1];
            node.keys[p] = middle;
            node.child[p + 1] = right;
            ++node.n;
        }
        if (node.n <= MAX) { disk.put(id, node); return -1; }
        Node right;
        right.leaf = node.leaf;
        int start = node.leaf ? MIN : MIN + 1;
        right.n = node.n - start;
        std::copy(node.keys + start, node.keys + node.n, right.keys);
        if (!node.leaf) std::copy(node.child + start, node.child + node.n + 1, right.child);
        pivot = node.keys[MIN];
        node.n = MIN;
        right.next = node.next;
        int new_id = disk.allocate(right);
        if (node.leaf) node.next = new_id;
        disk.put(id, node);
        return new_id;
    }
    void rebalance(Node &parent, int p) {
        Node node = disk.get(parent.child[p]);
        if (node.n >= MIN) return;
        if (p > 0) {
            Node left = disk.get(parent.child[p - 1]);
            if (left.n > MIN) {
                for (int j = node.n; j > 0; --j) node.keys[j] = node.keys[j - 1];
                if (node.leaf) {
                    node.keys[0] = left.keys[left.n - 1];
                    parent.keys[p - 1] = node.keys[0];
                } else {
                    for (int j = node.n + 1; j > 0; --j) node.child[j] = node.child[j - 1];
                    node.child[0] = left.child[left.n];
                    node.keys[0] = parent.keys[p - 1];
                    parent.keys[p - 1] = left.keys[left.n - 1];
                }
                --left.n; ++node.n;
                disk.put(parent.child[p - 1], left);
                disk.put(parent.child[p], node);
                return;
            }
        }
        if (p < parent.n) {
            Node right = disk.get(parent.child[p + 1]);
            if (right.n > MIN) {
                if (node.leaf) {
                    node.keys[node.n] = right.keys[0];
                    parent.keys[p] = right.keys[1];
                } else {
                    node.keys[node.n] = parent.keys[p];
                    node.child[node.n + 1] = right.child[0];
                    parent.keys[p] = right.keys[0];
                    for (int j = 0; j < right.n; ++j) right.child[j] = right.child[j + 1];
                }
                for (int j = 0; j + 1 < right.n; ++j) right.keys[j] = right.keys[j + 1];
                --right.n; ++node.n;
                disk.put(parent.child[p + 1], right);
                disk.put(parent.child[p], node);
                return;
            }
        }
        // Merge adjacent children and remove their separating fence.
        int l = p > 0 ? p - 1 : p;
        Node left = disk.get(parent.child[l]), right = disk.get(parent.child[l + 1]);
        if (!left.leaf) {
            left.keys[left.n++] = parent.keys[l];
            std::copy(right.child, right.child + right.n + 1, left.child + left.n);
        }
        std::copy(right.keys, right.keys + right.n, left.keys + left.n);
        left.n += right.n;
        left.next = right.next;
        disk.put(parent.child[l], left);
        disk.release(parent.child[l + 1]);
        for (int j = l; j + 1 < parent.n; ++j) parent.keys[j] = parent.keys[j + 1];
        for (int j = l + 1; j < parent.n; ++j) parent.child[j] = parent.child[j + 1];
        --parent.n;
    }
    bool erase(int id, const Key &key) {
        Node node = disk.get(id);
        if (node.leaf) {
            int p = std::lower_bound(node.keys, node.keys + node.n, key) - node.keys;
            if (p == node.n || !equal(node.keys[p], key)) return false;
            for (int j = p; j + 1 < node.n; ++j) node.keys[j] = node.keys[j + 1];
            --node.n;
        } else {
            int p = position(node, key);
            if (!erase(node.child[p], key)) return false;
            rebalance(node, p);
        }
        disk.put(id, node);
        return true;
    }
public:
    void insert(const Key &key) {
        Key pivot;
        int right = insert(disk.header.root, key, pivot);
        if (right == -1) return;
        Node root;
        root.leaf = 0; root.n = 1; root.keys[0] = pivot;
        root.child[0] = disk.header.root; root.child[1] = right;
        disk.header.root = disk.allocate(root);
    }
    void erase(const Key &key) {
        erase(disk.header.root, key);
        Node root = disk.get(disk.header.root);
        if (!root.leaf && root.n == 0) {
            disk.release(disk.header.root);
            disk.header.root = root.child[0];
        }
    }
    void find(Key key) {
        key.value = INT_MIN;
        Node node = disk.get(disk.header.root);
        while (!node.leaf) node = disk.get(node.child[position(node, key)]);
        int p = std::lower_bound(node.keys, node.keys + node.n, key) - node.keys;
        bool found = false, done = false;
        while (!done) {
            for (; p < node.n; ++p) {
                if (std::strcmp(node.keys[p].name, key.name) != 0) { done = true; break; }
                if (found) std::cout << ' ';
                std::cout << node.keys[p].value;
                found = true;
            }
            if (done || node.next == -1) break;
            node = disk.get(node.next);
            p = 0;
        }
        if (!found) std::cout << "null";
        std::cout << '\n';
    }
};

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    BPlusTree tree;
    int n;
    if (!(std::cin >> n)) return 0;
    std::string command, name;
    while (n--) {
        std::cin >> command >> name;
        Key key;
        std::memcpy(key.name, name.data(), name.size());
        if (command == "find") tree.find(key);
        else {
            std::cin >> key.value;
            if (command == "insert") tree.insert(key); else tree.erase(key);
        }
    }
}
