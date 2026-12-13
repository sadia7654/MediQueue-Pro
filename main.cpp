#include <algorithm>
#include <queue>
#include <sstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <emscripten/bind.h>

using namespace std;
using namespace emscripten;

struct Patient {
    int id;
    string name;
    int age;
    string department;
    bool emergency;
    long long order;
    bool served;
};

static string esc(const string& s) {
    string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out;
}
static string patientJson(const Patient& p) {
    ostringstream o;
    o << "{\"id\":" << p.id << ",\"name\":\"" << esc(p.name)
      << "\",\"age\":" << p.age << ",\"department\":\"" << esc(p.department)
      << "\",\"emergency\":" << (p.emergency ? "true" : "false")
      << ",\"served\":" << (p.served ? "true" : "false")
      << ",\"order\":" << p.order << "}";
    return o.str();
}

// Binary Search Tree for patient ID lookup.
class PatientBST {
    struct Node {
        int key;
        Node *left, *right;
        explicit Node(int k) : key(k), left(nullptr), right(nullptr) {}
    };
    Node* root = nullptr;
    Node* insertNode(Node* n, int k) {
        if (!n) return new Node(k);
        if (k < n->key) n->left = insertNode(n->left, k);
        else if (k > n->key) n->right = insertNode(n->right, k);
        return n;
    }
    bool containsNode(Node* n, int k) const {
        if (!n) return false;
        if (k == n->key) return true;
        return k < n->key ? containsNode(n->left, k) : containsNode(n->right, k);
    }
    Node* minNode(Node* n) {
        while (n && n->left) n = n->left;
        return n;
    }
    Node* eraseNode(Node* n, int k) {
        if (!n) return nullptr;
        if (k < n->key) n->left = eraseNode(n->left, k);
        else if (k > n->key) n->right = eraseNode(n->right, k);
        else {
            if (!n->left) { Node* r = n->right; delete n; return r; }
            if (!n->right) { Node* l = n->left; delete n; return l; }
            Node* m = minNode(n->right);
            n->key = m->key;
            n->right = eraseNode(n->right, m->key);
        }
        return n;
    }
    void clearNode(Node* n) {
        if (!n) return;
        clearNode(n->left); clearNode(n->right); delete n;
    }
public:
    ~PatientBST() { clearNode(root); }
    void insert(int k) { root = insertNode(root, k); }
    bool contains(int k) const { return containsNode(root, k); }
    void erase(int k) { root = eraseNode(root, k); }
    void clear() { clearNode(root); root = nullptr; }
};

class MediQueue {
    // Linked list owns patient records.
    struct RecordNode {
        Patient data;
        RecordNode* next;
        explicit RecordNode(const Patient& p) : data(p), next(nullptr) {}
    };
    RecordNode* head = nullptr;
    PatientBST index;
    queue<int> normalQueue;
    struct EmergencyCompare {
        bool operator()(const pair<long long,int>& a, const pair<long long,int>& b) const {
            return a.first > b.first; // earlier registration first
        }
    };
    priority_queue<pair<long long,int>, vector<pair<long long,int>>, EmergencyCompare> emergencyQueue;
    vector<string> activityStack;
    long long nextOrder = 1;

    RecordNode* findNode(int id) const {
        for (RecordNode* n = head; n; n = n->next)
            if (n->data.id == id) return n;
        return nullptr;
    }
    void log(const string& s) {
        activityStack.push_back(s);
        if (activityStack.size() > 100) activityStack.erase(activityStack.begin());
    }
    void rebuildQueues() {
        queue<int> nq;
        priority_queue<pair<long long,int>, vector<pair<long long,int>>, EmergencyCompare> eq;
        vector<Patient> all;
        for (RecordNode* n = head; n; n = n->next)
            if (!n->data.served) all.push_back(n->data);
        sort(all.begin(), all.end(), [](const Patient& a, const Patient& b){ return a.order < b.order; });
        for (const auto& p : all) {
            if (p.emergency) eq.push({p.order, p.id});
            else nq.push(p.id);
        }
        normalQueue = nq;
        emergencyQueue = eq;
    }
    void appendRecord(const Patient& p) {
        RecordNode* node = new RecordNode(p);
        if (!head) head = node;
        else {
            RecordNode* tail = head;
            while (tail->next) tail = tail->next;
            tail->next = node;
        }
        index.insert(p.id);
    }
public:
    ~MediQueue() { clear(); }
    void clear() {
        while (head) { RecordNode* t = head; head = head->next; delete t; }
        index.clear();
        while (!normalQueue.empty()) normalQueue.pop();
        while (!emergencyQueue.empty()) emergencyQueue.pop();
        activityStack.clear();
        nextOrder = 1;
    }
    bool addPatient(int id, const string& name, int age, const string& department, bool emergency) {
        if (id <= 0 || name.empty() || age < 0 || age > 120 || department.empty() || index.contains(id)) return false;
        Patient p{id, name, age, department, emergency, nextOrder++, false};
        appendRecord(p);
        rebuildQueues();
        log("Registered " + name + " (ID " + to_string(id) + ")");
        return true;
    }
    bool updatePatient(int id, const string& name, int age, const string& department, bool emergency) {
        RecordNode* n = findNode(id);
        if (!n || n->data.served || name.empty() || age < 0 || age > 120 || department.empty()) return false;
        n->data.name = name; n->data.age = age; n->data.department = department; n->data.emergency = emergency;
        rebuildQueues();
        log("Updated patient ID " + to_string(id));
        return true;
    }
    bool deletePatient(int id) {
        RecordNode *cur = head, *prev = nullptr;
        while (cur && cur->data.id != id) { prev = cur; cur = cur->next; }
        if (!cur) return false;
        if (prev) prev->next = cur->next; else head = cur->next;
        delete cur;
        index.erase(id);
        rebuildQueues();
        log("Deleted patient ID " + to_string(id));
        return true;
    }
    string searchPatient(int id) const {
        if (!index.contains(id)) return "null";
        RecordNode* n = findNode(id);
        return n ? patientJson(n->data) : "null";
    }
    string getPatientsJson() const {
        ostringstream o; o << "[";
        bool first = true;
        for (RecordNode* n = head; n; n = n->next) {
            if (!first) o << ",";
            first = false; o << patientJson(n->data);
        }
        o << "]"; return o.str();
    }
    string getQueueJson() const {
        ostringstream o; o << "{\"emergency\":[";
        auto eq = emergencyQueue; bool first = true;
        while (!eq.empty()) {
            int id = eq.top().second; eq.pop();
            RecordNode* n = findNode(id);
            if (n) { if (!first) o << ","; first = false; o << patientJson(n->data); }
        }
        o << "],\"normal\":[";
        auto nq = normalQueue; first = true;
        while (!nq.empty()) {
            int id = nq.front(); nq.pop();
            RecordNode* n = findNode(id);
            if (n) { if (!first) o << ","; first = false; o << patientJson(n->data); }
        }
        o << "]}"; return o.str();
    }
    string serveNextPatient() {
        int id = -1;
        if (!emergencyQueue.empty()) { id = emergencyQueue.top().second; emergencyQueue.pop(); }
        else if (!normalQueue.empty()) { id = normalQueue.front(); normalQueue.pop(); }
        if (id == -1) return "null";
        RecordNode* n = findNode(id);
        if (!n) return "null";
        n->data.served = true;
        log("Served " + n->data.name + " (ID " + to_string(id) + ")");
        string result = patientJson(n->data);
        rebuildQueues();
        return result;
    }
    string getActivityJson() const {
        ostringstream o; o << "[";
        bool first = true;
        for (auto it = activityStack.rbegin(); it != activityStack.rend(); ++it) {
            if (!first) o << ",";
            first = false; o << "\"" << esc(*it) << "\"";
        }
        o << "]"; return o.str();
    }
    string getStatsJson() const {
        int total=0, waiting=0, emergencies=0, served=0;
        for (RecordNode* n=head; n; n=n->next) {
            total++;
            if (n->data.served) served++;
            else { waiting++; if (n->data.emergency) emergencies++; }
        }
        ostringstream o;
        o << "{\"total\":"<<total<<",\"waiting\":"<<waiting
          <<",\"emergency\":"<<emergencies<<",\"served\":"<<served<<"}";
        return o.str();
    }
    void importPatient(int id, const string& name, int age, const string& department, bool emergency, bool served) {
        if (id <= 0 || name.empty() || department.empty() || index.contains(id)) return;
        Patient p{id,name,age,department,emergency,nextOrder++,served};
        appendRecord(p); rebuildQueues();
    }
};

EMSCRIPTEN_BINDINGS(medi_queue_module) {
    class_<MediQueue>("MediQueue")
        .constructor<>()
        .function("addPatient", &MediQueue::addPatient)
        .function("updatePatient", &MediQueue::updatePatient)
        .function("deletePatient", &MediQueue::deletePatient)
        .function("searchPatient", &MediQueue::searchPatient)
        .function("getPatientsJson", &MediQueue::getPatientsJson)
        .function("getQueueJson", &MediQueue::getQueueJson)
        .function("serveNextPatient", &MediQueue::serveNextPatient)
        .function("getActivityJson", &MediQueue::getActivityJson)
        .function("getStatsJson", &MediQueue::getStatsJson)
        .function("importPatient", &MediQueue::importPatient);
}
