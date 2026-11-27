#include "table.hpp"

// Sequential reader for the header and low-bit-first packed entries.
class TableReader {
private:
  unsigned char m_buffer;
  int m_buffered_entry_count;
  fstream m_stream;

public:
  TableReader() = delete; 
  TableReader(int remaining_placements, const string &database_path, size_t configuration_count) noexcept;
  ~TableReader() noexcept {
    // Unused bits in the final byte are padding, not additional configurations.
    if (!m_stream) {
      cerr << "Read Error" << endl;
      terminate();
    }
    m_stream.close();
  }
  
  unsigned int read(size_t bits_per_entry) noexcept {
    assert(8 % bits_per_entry == 0);
    if(m_buffered_entry_count == 0) {
      if(!m_stream.read((char*)&m_buffer, 1U)) {
	std::cerr << "Error: failed to read byte from file\n";
	std::terminate();
      }
      m_buffered_entry_count = 8 / bits_per_entry;
    }

    unsigned int mask = (1U << bits_per_entry) - 1U;
    unsigned int label = static_cast<unsigned int>(m_buffer) & mask;
    
    m_buffer >>=  bits_per_entry;
    m_buffered_entry_count--;

    return label;
  }
};

TableReader::TableReader(int remaining_placements, const string &database_path, size_t configuration_count) noexcept
  : m_buffer(0), m_buffered_entry_count(0), m_stream(database_path, fstream::in | fstream::binary) {
  assert(remaining_placements >= 0 && remaining_placements <= 16);
  assert(database_path.size() > 0 && database_path.size() < 255);
  unsigned char header[8] = {};
  std::size_t header_configuration_count = 0ULL;
  if(!m_stream.read(reinterpret_cast<char*>(header), sizeof(header))) {
    cerr << "[error] Incomplete database header: " << database_path << endl;
    terminate();
  }
  
  for(int i = 0; i < 8; i++) {
    cout << "header[" << i << "]: " << (int)header[i] << endl;
  }

  for(int i = 5; i >= 0; i--){
    header_configuration_count *= 256ULL;    
    header_configuration_count += header[i+2];
  }
  
  if(header[0] != 0 || header[1] != remaining_placements) {
    cerr << "Header Error" << endl;
    terminate();
  }
  
  if(header_configuration_count != configuration_count) {
    cerr << "Size Error" << endl;
    terminate();
  }
}

Table::Table(int remaining_placements, const char* database_path, size_t bits_per_entry, unsigned long long int configuration_count) noexcept
  : m_bits_per_entry(bits_per_entry) {
  m_entries_per_word = 64 / m_bits_per_entry;
  m_word_count = (configuration_count + m_entries_per_word - 1ULL) / m_entries_per_word;

  if(m_bits_per_entry == 1) {
    m_label_bits = 1;
    m_game_length_bits = 0;
  } else if(m_bits_per_entry == 4) {
    m_label_bits = 2;
    m_game_length_bits = 2;
  } else {
    assert(m_bits_per_entry == 8);
    m_label_bits = 3;
    m_game_length_bits = 5;
  }

  assert(database_path && database_path[0] != '\0');
  cout << "[table] Reading database: " << database_path << endl;
  
  assert(remaining_placements >= 0 && remaining_placements <= 16);
  // set() reads neighboring bits, so initialize words before loading entries.
  m_table = new uint64_t [m_word_count]();

  // Preserve constructor behavior: missing input starts with unknown/zero entries.
  fstream database_file(database_path, fstream::in | fstream::binary);
  if(!database_file) {
    cout << "[table] Database unavailable; initializing unknown entries" << endl;
    for(size_t word_index = 0; word_index < m_word_count; word_index++) m_table[word_index] = v_unknown;
  } else {
    {   
      unsigned long long int win_count = 0, loss_count = 0, draw_count = 0, unknown_count = 0, last_unknown_id = 0;
      unsigned long long int no_win_count = 0, no_loss_count = 0;
      
      TableReader reader(remaining_placements, database_path, configuration_count);
      
      for(unsigned long long int i = 0; i < configuration_count; i++) {
	unsigned int entry = reader.read(m_bits_per_entry);
	unsigned int label = (unsigned int)((1U << m_label_bits) - 1U) & entry;
	
	if(label == v_win) {
	  win_count++;
	}else if(label == v_unknown) {
	  unknown_count++;
	  last_unknown_id = i;
	} else if(label == v_draw) {
	  draw_count++;
	} else if(label == v_no_loss) {
	  no_loss_count++;
	} else if(label == v_no_win) {
	  no_win_count++;
	} else {
	  loss_count++;
	} 
	set(i, entry);
      }

      if(m_bits_per_entry == 1) {
	cout << "[table] Loaded reachable entries: " << win_count << endl;
	cout << "[table] Loaded unreachable entries: " << unknown_count << endl;
      } else {
	assert(m_bits_per_entry == 4 || m_bits_per_entry == 8);
	cout << "[table] Loaded win labels: " << win_count << endl;
	cout << "[table] Loaded loss labels: " << loss_count << endl;
	cout << "[table] Loaded draw labels: " << draw_count << endl;
	cout << "[table] Loaded no-loss labels: " << no_loss_count << endl;
	cout << "[table] Loaded no-win labels: " << no_win_count << endl;
	cout << "[table] Loaded unknown labels: " << unknown_count << endl;
	cout << "[table] last unknown configuration ID: " << last_unknown_id << endl;
      }
    }
  }
  database_file.close();
}
