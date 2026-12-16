#ifndef DATA_STRUCTURES__SPARSE_MATRIX_H
#define DATA_STRUCTURES__SPARSE_MATRIX_H

#include <stdexcept>
#include <utility>
#include <vector>

#include "Sparse_Array.hpp"

namespace data_structures {

/// @brief A matrix of sparse rows, optionally symmetric.
/// @details A symmetric matrix keeps only the upper triangle: an index pair is ordered before
///          the lookup. Reading a cell fills it with the default value, as in `SparseArray`.
template <typename T, bool Symmetric = true, bool AutoOptimizing = true>
class SparseMatrix {

public:

    SparseMatrix() : SparseMatrix{0} {}
    SparseMatrix(size_t n) : SparseMatrix{n, n} {}

    SparseMatrix(size_t n, size_t m) : m_rowCount{n}, m_columnCount{m} {
        m_sparseMatrixData.reserve(m_rowCount);
        for (size_t i = 0; i < m_rowCount; ++i) {
            m_sparseMatrixData.emplace_back(m_columnCount);
        }
    }

    size_t getRowCount() const {return m_rowCount;}

    size_t getColCount() const {return m_columnCount;}

    const SparseArray<T, AutoOptimizing>& getIthRow(size_t i) const {
        validateRowIndex(i);
        return m_sparseMatrixData[i];
    }

    SparseArray<T, AutoOptimizing>& getIthRow(size_t i) {
        validateRowIndex(i);
        return m_sparseMatrixData[i];
    }

    /// @brief Reads a cell; an empty cell is filled with the default value first.
    const T& at(size_t i, size_t j) const {
        orderAndValidateIndices(i, j);
        return m_sparseMatrixData[i][j];
    }

    /// @brief Reads or writes a cell, filling an empty one with the default value.
    T& at(size_t i, size_t j) {
        orderAndValidateIndices(i, j);
        return m_sparseMatrixData[i][j];
    }

    /// @brief Tells whether a cell has been filled, without filling it.
    bool hasDataAt(size_t i, size_t j) const {
        orderAndValidateIndices(i, j);
        return m_sparseMatrixData[i].hasDataAt(j);
    }

    T dataAtOr(size_t i, size_t j, const T& t) const {
        if (hasDataAt(i, j)) return at(i, j);
        return t;
    }

    T dataAtOr(size_t i, size_t j, T&& t) const {
        if (hasDataAt(i, j)) return at(i, j);
        return std::move(t);
    }

private:

    void validateRowIndex(size_t i) const {
        if (i >= m_rowCount) {
            throw std::runtime_error{
                "Sparse Symmetric Matrix error: attempting to breach bounds of the matrix"
            };
        }
    }

    /// @brief Puts a symmetric matrix' index pair in upper triangle order and checks the bounds.
    void orderAndValidateIndices(size_t& i, size_t& j) const {
        if constexpr (Symmetric) {
            if (i > j) std::swap(i, j);
        }
        if (i >= m_rowCount || j >= m_columnCount) {
            throw std::runtime_error{
                "Sparse Symmetric Matrix error: attempting to breach bounds of the matrix"
            };
        }
    }

    size_t m_rowCount; 
    size_t m_columnCount;
    std::vector<SparseArray<T, AutoOptimizing>> m_sparseMatrixData;

};

}

#endif
