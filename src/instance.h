// The problem instance: 48 students, their friend / enemy lists, and the 6 x 8 room.
#pragma once
#include <bits/stdc++.h>

constexpr int N = 48;      // students = seats
constexpr int ROWS = 6;
constexpr int COLS = 8;    // seats (2k, 2k+1) of a row share a table

struct Instance {
    std::vector<std::string> names;      // student i has name names[i] (order of the input file)
    // Undirected pair weights, summing both directions of the friend / enemy lists:
    //   distanceWeight: +4 per "friend" listing, -3 per "enemy" listing (divided by d^2 in the score)
    //   tableWeight:    +5 per "friend" listing, -5 per "enemy" listing (if the two share a table)
    int distanceWeight[N][N] = {};
    int tableWeight[N][N] = {};
    // Room geometry
    int dist2[N][N];                     // squared Euclidean distance between seats
    bool sameTable[N][N];

    void load(const std::string& path) {
        std::ifstream in(path);
        if (!in) throw std::runtime_error("cannot open " + path);
        std::string line;
        std::getline(in, line);          // "6 8"
        std::vector<std::vector<std::string>> blocks;
        std::vector<std::string> block;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find_first_not_of(" \t") == std::string::npos) {
                if (!block.empty()) { blocks.push_back(block); block.clear(); }
            } else {
                block.push_back(line);
            }
        }
        if (!block.empty()) blocks.push_back(block);
        names = blocks[0];
        if ((int)names.size() != N) throw std::runtime_error("expected 48 students");
        for (int list = 0; list < 2; list++) {            // block 1: friends, block 2: enemies
            for (const std::string& l : blocks[list + 1]) {
                size_t colon = l.find(':');
                int a = index(trim(l.substr(0, colon)));
                std::stringstream rest(l.substr(colon + 1));
                std::string other;
                while (std::getline(rest, other, ',')) {
                    other = trim(other);
                    if (other.empty()) continue;
                    int b = index(other);
                    distanceWeight[a][b] += list == 0 ? 4 : -3;
                    tableWeight[a][b] += list == 0 ? 5 : -5;
                    distanceWeight[b][a] = distanceWeight[a][b];
                    tableWeight[b][a] = tableWeight[a][b];
                }
            }
        }
        for (int p = 0; p < N; p++)
            for (int q = 0; q < N; q++) {
                int dr = p / COLS - q / COLS, dc = p % COLS - q % COLS;
                dist2[p][q] = dr * dr + dc * dc;
                sameTable[p][q] = p != q && p / COLS == q / COLS && (p % COLS) / 2 == (q % COLS) / 2;
            }
    }

    int index(const std::string& name) const {
        for (int i = 0; i < N; i++)
            if (names[i] == name) return i;
        throw std::runtime_error("unknown student " + name);
    }

    bool related(int a, int b) const { return distanceWeight[a][b] != 0 || tableWeight[a][b] != 0; }

    // Reads a seating (student names in seat order, any whitespace, header numbers ignored);
    // returns seatOf[student].
    std::vector<int> readSeating(const std::string& path) const {
        std::ifstream in(path);
        std::vector<int> seatOf(N, -1);
        std::string word;
        int seat = 0;
        while (seat < N && in >> word) {
            auto it = std::find(names.begin(), names.end(), word);
            if (it != names.end()) seatOf[it - names.begin()] = seat++;
        }
        if (seat != N) throw std::runtime_error("incomplete seating in " + path);
        return seatOf;
    }

private:
    static std::string trim(const std::string& s) {
        size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }
};
