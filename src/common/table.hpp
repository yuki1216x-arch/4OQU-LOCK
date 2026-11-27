#ifndef INCLUDE_TABLE
#define INCLUDE_TABLE
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <exception>
#include <fstream>
#include <string>

using std::fstream;
using std::size_t;
using std::string;
using std::cout;
using std::cerr;
using std::endl;
using std::terminate;

// Stored label values are part of the existing binary format.
enum { v_unknown = 0, v_win = 1, v_loss = 2, v_draw = 3, v_no_loss = 4, v_no_win = 5};

// An in-memory table indexed by configuration ID.
// 1 bit: reachability; 4 bits: 2 label + 2 game-length bits;
// 8 bits: 3 label + 5 game-length bits. Length bits are above label bits.
class Table {
private:
  uint64_t *m_table;   // Packed entries; first entry occupies the high bits of each word.
  unsigned long long int m_word_count;
  size_t m_bits_per_entry;
  size_t m_entries_per_word;
  size_t m_label_bits;
  size_t m_game_length_bits;

  unsigned int pack_entry(unsigned int label, unsigned int game_length) noexcept {
    if(label != v_win && label != v_loss) assert(game_length == 0);
    return (((unsigned int)((1U << m_game_length_bits) - 1U) & game_length) << m_label_bits) | ((unsigned int)((1U << m_label_bits) - 1U) & label);
  }

public:
  Table(int remaining_placements, const char* database_path, size_t bits_per_entry, unsigned long long int configuration_count) noexcept;
  ~Table() noexcept { delete [] m_table; }

  // Return the packed label and game length, or the reachability bit.
  unsigned int get(unsigned long long int id) const noexcept {
    unsigned long long int word_index = id / m_entries_per_word;
    unsigned long long int bit_offset = (id % m_entries_per_word) * m_bits_per_entry;
    assert(word_index < m_word_count);
    unsigned int entry = (unsigned int)((1U << m_bits_per_entry) - 1U) & (unsigned int)(m_table[word_index] >> (64ULL - bit_offset - m_bits_per_entry));
    return entry;
  }
  unsigned int get_label(unsigned long long int id) const noexcept { return (unsigned int)((1U << m_label_bits) - 1U) & get(id); }
  unsigned int get_game_length(unsigned long long int id) const noexcept { return (unsigned int)((1U << m_game_length_bits) - 1U) & (get(id) >> m_label_bits); }
  
  // Replace one entry while preserving neighboring entries.
  void set(unsigned long long int id, unsigned int entry) noexcept {
    unsigned long long int word_index = id / m_entries_per_word;
    unsigned long long int bit_offset = (id % m_entries_per_word) * m_bits_per_entry;
    unsigned long long int mask = (unsigned long long int)((1U << m_bits_per_entry) - 1U) << (64ULL - bit_offset - m_bits_per_entry);
    assert(word_index < m_word_count);
    unsigned long long int remaining_bits = m_table[word_index] & ~mask;
    m_table[word_index] = remaining_bits | ((unsigned long long int)entry << (64ULL - bit_offset - m_bits_per_entry));
  }
  void set(unsigned long long int id, unsigned int label, unsigned int game_length) noexcept { set(id, pack_entry(label, game_length)); }
};

// Sequential writer: 8-byte header, followed by entries packed low bits first.
// Header: reserved 0, remaining placements, six-byte little-endian entry count.
// Call flush() before destruction to zero-pad the last partial byte.
class TableWriter {
private:
  unsigned char m_buffer;
  int m_buffered_entry_count;
  fstream m_stream;
  size_t m_bits_per_entry;

public:
  TableWriter() = delete;
  TableWriter(int remaining_placements, const string &database_path, size_t configuration_count, size_t bits_per_entry) noexcept
    : m_buffer(0), m_buffered_entry_count(0), m_stream(database_path, fstream::out | fstream::binary | fstream::trunc), m_bits_per_entry(bits_per_entry) {
    assert(remaining_placements >= 0 && remaining_placements <= 16);
    assert(database_path.size() > 0 && database_path.size() < 255);
    cout << "[table] Writing database: " << database_path << endl;
    unsigned char header[8] = {0};
    header[0] = 0;
    header[1] = (unsigned char)remaining_placements;
    for(int i = 2; i < 8; i++){
      header[i] = configuration_count % 256U;
      configuration_count /= 256U;
    }
    m_stream.write((char *)header, 8U);
  }
  
  ~TableWriter() noexcept {
    assert(m_buffered_entry_count == 0);
    if (!m_stream) {
      cerr << "Write Error" << endl;
      terminate();
    }
    m_stream.close();
  }

  void write(unsigned int entry) noexcept {
    m_buffer |= static_cast<unsigned char>(entry << (m_buffered_entry_count * m_bits_per_entry));
    if(++m_buffered_entry_count < static_cast<int>(8 / m_bits_per_entry)) return;
    m_stream.write((char*)&m_buffer, 1U);
    m_buffered_entry_count = 0;
    m_buffer = 0U;
  }

  // Padding entries do not change the header entry count.
  void flush() noexcept {
    while(m_buffered_entry_count != 0) {
      write(0);
    }
  }
};

#endif
