#ifndef LRU_CACHE_H
#define LRU_CACHE_H

#include <unordered_map>
#include <mutex>
#include <shared_mutex>
#include <vector>
#include <optional>
#include <stdexcept>
#include <iostream>

template <typename Mutex>
struct LockTraits {
    using ReadLock = std::unique_lock<Mutex>;
    using WriteLock = std::unique_lock<Mutex>;
};

template <>
struct LockTraits<std::shared_mutex> {
    using ReadLock = std::shared_lock<std::shared_mutex>;
    using WriteLock = std::unique_lock<std::shared_mutex>;
};

template<typename Key, typename Value>
struct Node {
    Key key;
    Value value;
    Node* prev;
    Node* next;

    Node() : prev(nullptr), next(nullptr) {}
    Node(const Key& k, const Value& v) : key(k), value(v), prev(nullptr), next(nullptr) {}
    Node(const Key& k, Value&& v) : key(k), value(std::move(v)), prev(nullptr), next(nullptr) {}
};

template<typename Key, typename Value>
class NodePool {
public:
    explicit NodePool(size_t capacity) : pool_(capacity) {
        if (capacity > 0) {
            free_head_ = &pool_[0];
            for (size_t i = 0; i < capacity - 1; ++i) {
                pool_[i].next = &pool_[i + 1];
            }
            pool_[capacity - 1].next = nullptr;
        } else {
            free_head_ = nullptr;
        }
    }

    Node<Key, Value>* allocate(const Key& key, Value&& value) {
        if (!free_head_) return nullptr;
        Node<Key, Value>* node = free_head_;
        free_head_ = free_head_->next;
        new (node) Node<Key, Value>(key, std::move(value));
        return node;
    }
    
    void deallocate(Node<Key, Value>* node) {
        node->~Node();
        node->next = free_head_;
        free_head_ = node;
    }

private:
    std::vector<Node<Key, Value>> pool_;
    Node<Key, Value>* free_head_;
};

template<typename Key, typename Value, typename MutexType = std::shared_mutex, bool UsePool = true>
class LRUCache {
public:
    explicit LRUCache(size_t capacity) : capacity_(capacity), pool_(UsePool ? capacity : 0) {
        head_ = new Node<Key, Value>();
        tail_ = new Node<Key, Value>();
        head_->next = tail_;
        tail_->prev = head_;
    }

    ~LRUCache() {
        Node<Key, Value>* current = head_;
        while (current) {
            Node<Key, Value>* next = current->next;
            if constexpr (UsePool) {
                if (current == head_ || current == tail_) {
                   delete current;
                }
            } else {
                delete current;
            }
            current = next;
        }
    }

    std::optional<Value> get(const Key& key) {
        typename LockTraits<MutexType>::ReadLock read_lock(mutex_);
        auto it = cache_.find(key);
        if (it == cache_.end()) {
            return std::nullopt;
        }
        
        Node<Key, Value>* node = it->second;
        
        read_lock.unlock();
        typename LockTraits<MutexType>::WriteLock write_lock(mutex_);
        
        it = cache_.find(key);
        if (it == cache_.end()) {
             return std::nullopt;
        }
        node = it->second;
        
        remove_node(node);
        add_node_to_head(node);
        
        return node->value;
    }

    void put(const Key& key, Value value) {
        typename LockTraits<MutexType>::WriteLock lock(mutex_);
        
        auto it = cache_.find(key);
        if (it != cache_.end()) {
            Node<Key, Value>* node = it->second;
            node->value = std::move(value);
            remove_node(node);
            add_node_to_head(node);
        } else {
            Node<Key, Value>* new_node = nullptr;
            if constexpr (UsePool) {
                new_node = pool_.allocate(key, std::move(value));
                if (!new_node) {
                    new_node = allocate_by_eviction(key, std::move(value));
                }
            } else {
                new_node = new Node<Key, Value>(key, std::move(value));
            }
            
            if (new_node) {
                cache_[key] = new_node;
                add_node_to_head(new_node);

                if (cache_.size() > capacity_) {
                    evict_tail();
                }
            }
        }
    }

private:
    void add_node_to_head(Node<Key, Value>* node) {
        node->prev = head_;
        node->next = head_->next;
        head_->next->prev = node;
        head_->next = node;
    }

    void remove_node(Node<Key, Value>* node) {
        node->prev->next = node->next;
        node->next->prev = node->prev;
    }

    void evict_tail() {
        Node<Key, Value>* lru_node = tail_->prev;
        if (lru_node != head_) {
            remove_node(lru_node);
            cache_.erase(lru_node->key);
            if constexpr (UsePool) {
                pool_.deallocate(lru_node);
            } else {
                delete lru_node;
            }
        }
    }
    
    Node<Key, Value>* allocate_by_eviction(const Key& key, Value&& value) {
        Node<Key, Value>* lru_node = tail_->prev;
        if (lru_node != head_) {
            remove_node(lru_node);
            cache_.erase(lru_node->key);
            pool_.deallocate(lru_node);
            return pool_.allocate(key, std::move(value));
        }
        return nullptr;
    }

    size_t capacity_;
    std::unordered_map<Key, Node<Key, Value>*> cache_;
    Node<Key, Value>* head_;
    Node<Key, Value>* tail_;
    NodePool<Key, Value> pool_;
    MutexType mutex_;
};

#endif // LRU_CACHE_H
