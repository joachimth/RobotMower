#include "CoverageMap.h"

static const int MARGIN = 200; // Plads uden om feltet (cm)

void CoverageMap::begin(int fieldLength, int fieldWidth, bool fieldLeft) {
    memset(cells, 0, sizeof(cells));
    cutCells = 0;

    int largest = max(fieldLength, fieldWidth) + 2 * MARGIN;
    cellSize = max(10, (largest + SIZE - 1) / SIZE);

    float span = SIZE * cellSize;
    originForward = fieldLength / 2.0f - span / 2.0f;
    originRight = (fieldLeft ? -fieldWidth : fieldWidth) / 2.0f - span / 2.0f;
}

CoverageMap::Cell CoverageMap::get(int row, int col) const {
    int i = row * SIZE + col;
    return (Cell)((cells[i / 4] >> (i % 4 * 2)) & 3);
}

void CoverageMap::set(int row, int col, Cell value) {
    int i = row * SIZE + col;
    int shift = i % 4 * 2;
    cells[i / 4] = (cells[i / 4] & ~(3 << shift)) | (value << shift);
}

void CoverageMap::mark(float forward, float right, float radius, Cell value) {
    float centerRow = (forward - originForward) / cellSize - 0.5f;
    float centerCol = (right - originRight) / cellSize - 0.5f;
    float r = radius / cellSize;

    for (int row = max(0, (int)ceilf(centerRow - r)); row <= min(SIZE - 1, (int)floorf(centerRow + r)); row++) {
        for (int col = max(0, (int)ceilf(centerCol - r)); col <= min(SIZE - 1, (int)floorf(centerCol + r)); col++) {
            float dr = row - centerRow, dc = col - centerCol;
            if (dr * dr + dc * dc > r * r) {
                continue;
            }
            Cell old = get(row, col);
            if (value == CUT && old != CUT) {
                set(row, col, CUT);
                cutCells = cutCells + 1;
            } else if (value != CUT && old != CUT && old != value) {
                set(row, col, value);
            }
        }
    }
}

void CoverageMap::recount() {
    int count = 0;
    for (int row = 0; row < SIZE; row++) {
        for (int col = 0; col < SIZE; col++) {
            count += get(row, col) == CUT;
        }
    }
    cutCells = count;
}

float CoverageMap::getCutArea() const {
    return cutCells * (float)cellSize * cellSize / 10000.0f;
}

String CoverageMap::toJSON(float robotForward, float robotRight) const {
    // Find den brugte del
    int top = SIZE, bottom = -1, left = SIZE, right = -1;
    for (int row = 0; row < SIZE; row++) {
        for (int col = 0; col < SIZE; col++) {
            if (get(row, col) != UNSEEN) {
                top = min(top, row);
                bottom = max(bottom, row);
                left = min(left, col);
                right = max(right, col);
            }
        }
    }

    String json;
    json.reserve(200 + (bottom >= 0 ? (bottom - top + 1) * (right - left + 4) : 0));
    json += "{\"cell\":" + String(cellSize);
    json += ",\"forward\":" + String(bottom >= 0 ? originForward + top * cellSize : 0.0f, 0);
    json += ",\"right\":" + String(bottom >= 0 ? originRight + left * cellSize : 0.0f, 0);
    json += ",\"robot\":{\"forward\":" + String(robotForward, 0);
    json += ",\"right\":" + String(robotRight, 0);
    json += "},\"rows\":[";

    char line[SIZE + 4];
    for (int row = top; row <= bottom; row++) {
        int n = 0;
        if (row > top) {
            line[n++] = ',';
        }
        line[n++] = '"';
        for (int col = left; col <= right; col++) {
            line[n++] = '0' + get(row, col);
        }
        line[n++] = '"';
        line[n] = 0;
        json += line;
    }

    json += "]}";
    return json;
}
