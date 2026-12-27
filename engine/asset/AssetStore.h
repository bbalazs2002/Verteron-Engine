#pragma once

// Asynchronous, reference-counted asset storage for one asset type.
//
// Lifecycle (Architecture 5.6): Load() returns immediately with a reference in the Loading state;
// the loader runs on a worker thread and pushes a completion command into the store's own command
// queue; ProcessCompletions() applies them on the main thread at the start of a frame (Ready / Failed).
// When the last reference goes away the asset is released by CollectGarbage() (called once per frame),
// never in the middle of a frame.
//
// Hot reload: Reload(path) loads the asset again in the background while the old value stays usable;
// the new value replaces it atomically at the next ProcessCompletions() and Revision() increments.
// A failed reload keeps the old value (the error is reported through Error()).
//
// The completion queue is owned by the store (not shared), so destroying the store can never leave a
// command behind that points to it: the destructor waits for running loads and drops their results.
//
// Threading: everything except the loader is main-thread only. Loaders run on workers and must not
// touch the store.

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "core/Assert.h"
#include "core/command/CommandQueue.h"
#include "core/jobs/JobSystem.h"
#include "core/memory/Handle.h"

namespace vt {

enum class AssetState : u8 { Loading, Ready, Failed };

template <typename T>
class AssetStore;

// Copyable, counted reference to an asset. A default-constructed reference is empty.
template <typename T>
class AssetRef {
public:
    AssetRef() = default;
    AssetRef(const AssetRef& other) : m_store(other.m_store), m_handle(other.m_handle) { Retain(); }
    AssetRef(AssetRef&& other) noexcept
        : m_store(std::exchange(other.m_store, nullptr)), m_handle(std::exchange(other.m_handle, {})) {}
    AssetRef& operator=(AssetRef other) noexcept {
        std::swap(m_store, other.m_store);
        std::swap(m_handle, other.m_handle);
        return *this;
    }
    ~AssetRef() { Reset(); }

    void Reset() {
        if (m_store != nullptr) {
            m_store->Unref(m_handle);
            m_store = nullptr;
            m_handle = {};
        }
    }

    explicit operator bool() const { return m_store != nullptr; }
    AssetState State() const { return m_store->StateOf(m_handle); }
    bool IsReady() const { return m_store != nullptr && State() == AssetState::Ready; }
    // Null unless Ready.
    const T* Get() const { return m_store != nullptr ? m_store->ValueOf(m_handle) : nullptr; }
    const std::string& Error() const { return m_store->ErrorOf(m_handle); }
    // Increments every time a (re)load delivers a new value; lets users rebuild derived data.
    u32 Revision() const { return m_store->RevisionOf(m_handle); }

private:
    friend class AssetStore<T>;
    struct Tag;
    AssetRef(AssetStore<T>* store, Handle<Tag> handle) : m_store(store), m_handle(handle) { Retain(); }
    void Retain() {
        if (m_store != nullptr) {
            m_store->Ref(m_handle);
        }
    }

    AssetStore<T>* m_store = nullptr;
    Handle<Tag> m_handle;
};

template <typename T>
class AssetStore {
public:
    // Runs on a worker thread: loads `path`, returning the value or nullopt with `error` set.
    using Loader = std::function<std::optional<T>(const std::string& path, std::string& error)>;

    AssetStore(JobSystem& jobs, Loader loader) : m_jobs(jobs), m_loader(std::move(loader)) {}

    // Waits for running loads, then destroys their unapplied results together with every asset.
    ~AssetStore() {
        m_jobs.Wait(m_inFlight);
        m_completions.Clear();
        VT_ASSERT(LiveReferences() == 0, "asset store destroyed while references are alive");
        m_entries.Clear();
    }
    VT_NON_MOVABLE(AssetStore);

    // Returns a reference to the asset at `path`, starting a load if it is not loaded or loading yet.
    AssetRef<T> Load(std::string_view path) {
        const std::string key(path);
        if (const auto it = m_byPath.find(key); it != m_byPath.end()) {
            return AssetRef<T>(this, it->second);
        }
        const HandleT handle = m_entries.Create();
        Entry& entry = *m_entries.Get(handle);
        entry.path = key;
        m_byPath.emplace(key, handle);
        StartLoad(handle, key);
        return AssetRef<T>(this, handle);
    }

    // Applies the results of finished loads. Call once per frame on the main thread.
    void ProcessCompletions() { m_completions.Execute(); }

    // Releases every asset without references. Call once per frame (after ProcessCompletions).
    usize CollectGarbage() {
        usize released = 0;
        for (auto it = m_byPath.begin(); it != m_byPath.end();) {
            Entry& entry = *m_entries.Get(it->second);
            if (entry.references == 0 && !entry.loading) {
                m_entries.Destroy(it->second);
                it = m_byPath.erase(it);
                ++released;
            } else {
                ++it;
            }
        }
        return released;
    }

    // Starts reloading the asset at `path` if it is loaded; returns false if the store does not have it.
    bool Reload(std::string_view path) {
        const auto it = m_byPath.find(std::string(path));
        if (it == m_byPath.end()) {
            return false;
        }
        Entry& entry = *m_entries.Get(it->second);
        if (entry.loading) {
            entry.reloadQueued = true; // the source changed again during the load
        } else {
            entry.loading = true;
            StartLoad(it->second, entry.path);
        }
        return true;
    }

    usize Count() const { return m_entries.Size(); }
    bool HasPendingWork() const { return !m_inFlight.IsDone() || m_pendingCompletions != 0; }

private:
    friend class AssetRef<T>;
    using HandleT = Handle<typename AssetRef<T>::Tag>;

    struct Entry {
        std::string path;
        AssetState state = AssetState::Loading;
        std::optional<T> value;
        std::string error;
        u32 references = 0;
        u32 revision = 0;
        bool loading = true;
        bool reloadQueued = false;
    };

    class CompleteCommand final : public ICommand {
    public:
        CompleteCommand(AssetStore* store, HandleT handle, std::optional<T>&& value, std::string&& error)
            : m_store(store), m_handle(handle), m_value(std::move(value)), m_error(std::move(error)) {}
        void Execute() override { m_store->Complete(m_handle, std::move(m_value), std::move(m_error)); }

    private:
        AssetStore* m_store;
        HandleT m_handle;
        std::optional<T> m_value;
        std::string m_error;
    };

    void StartLoad(HandleT handle, std::string path) {
        ++m_pendingCompletions;
        m_jobs.Submit(
            [this, handle, path = std::move(path)] {
                std::string error;
                std::optional<T> value = m_loader(path, error);
                if (!value && error.empty()) {
                    error = "loader returned no value";
                }
                m_completions.Push<CompleteCommand>(this, handle, std::move(value), std::move(error));
            },
            &m_inFlight);
    }

    void Complete(HandleT handle, std::optional<T>&& value, std::string&& error) {
        --m_pendingCompletions;
        Entry* entry = m_entries.Get(handle);
        VT_ASSERT(entry != nullptr, "completion for an unknown asset");
        entry->loading = false;
        if (value) {
            entry->value = std::move(value);
            entry->error.clear();
            entry->state = AssetState::Ready;
            ++entry->revision;
        } else {
            entry->error = std::move(error);
            if (!entry->value) {
                entry->state = AssetState::Failed; // a failed reload keeps the previous value
            }
        }
        if (entry->reloadQueued) {
            entry->reloadQueued = false;
            entry->loading = true;
            StartLoad(handle, entry->path);
        }
    }

    void Ref(HandleT handle) { ++m_entries.Get(handle)->references; }
    void Unref(HandleT handle) {
        Entry* entry = m_entries.Get(handle);
        VT_ASSERT(entry != nullptr && entry->references > 0, "reference count underflow");
        --entry->references;
    }
    AssetState StateOf(HandleT handle) const { return m_entries.Get(handle)->state; }
    const T* ValueOf(HandleT handle) const {
        const Entry* entry = m_entries.Get(handle);
        return entry->state == AssetState::Ready ? &*entry->value : nullptr;
    }
    const std::string& ErrorOf(HandleT handle) const { return m_entries.Get(handle)->error; }
    u32 RevisionOf(HandleT handle) const { return m_entries.Get(handle)->revision; }

    usize LiveReferences() {
        usize count = 0;
        m_entries.ForEach([&](HandleT, Entry& entry) { count += entry.references; });
        return count;
    }

    JobSystem& m_jobs;
    Loader m_loader;
    HandlePool<Entry, typename AssetRef<T>::Tag> m_entries;
    std::unordered_map<std::string, HandleT> m_byPath;
    CommandQueue m_completions;
    JobCounter m_inFlight;
    u32 m_pendingCompletions = 0;
};

} // namespace vt
