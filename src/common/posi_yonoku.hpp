#ifndef POSI_YONOKU_H
#define POSI_YONOKU_H

class ZDD;

// A board cell or hand slot; pieces[0] is the bottom piece.
struct LocationInfo {
    unsigned int height;
  char pieces[2];
};

// Place a hand piece, then optionally move an unlocked board piece.
// A movement endpoint of 100 means that no board piece is moved.
struct Action {
  int hand_source;   // Hand slot supplying the placed piece.
  int placement_destination;   // Empty board cell receiving that piece.
  int move_source;   // Source of the optional board move.
  int move_destination;   // Destination of the optional board move.
};

class Position {
private:
  LocationInfo m_locations[46];
  int m_component_visited[16];
public:
  Position() noexcept;
  Position(unsigned long long int x, const ZDD& zdd) noexcept;
  void load_configuration(unsigned long long int x, const ZDD& zdd) noexcept;
  // Reconstruct one physical board from the compatible-board array.
  void load_compatible_configuration(unsigned char compatible_boards[12][46], int n) noexcept;
  // Swap hands and hide the new player hand colors.
  void switch_to_opponent_view() noexcept;
  void hide_player_hand_colors() noexcept;
  void print() const noexcept;
  // Return an action count, or -1 win, -2 loss, -3 unknown for a terminal state.
  int generate_legal_actions(Action actions[1000], int viewpoint, int iteration) noexcept;
  unsigned long long int get_zdd_id(const ZDD& zdd) const noexcept;
  int get_object_state_id(const LocationInfo& a) noexcept;
  // Fill up to 12 compatible physical boards for this viewpoint and iteration.
  int enumerate_compatible_configurations(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept;
  bool opponent_has_hidden_information(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept;
  void set_unknown(int a) noexcept;
  // Legacy helpers retained for compatibility; not used by the current analysis.
  bool has_legacy_white_move() const noexcept;
  int count_connected_pieces(int x, int y, int z) noexcept;
  int check_placement_component(int a, int b) noexcept;
  bool are_hand_endpoints_empty() noexcept;
  bool check_legacy_configuration() noexcept;
  // Return 0 ongoing, 2 viewpoint win, 3 viewpoint loss, or 10 draw.
  int apply_action(const Action& action, int viewpoint, int iteration) noexcept;
  // Return 0 ongoing, 2 viewpoint win, or 3 viewpoint loss.
  int terminal_result(int viewpoint, int iteration) noexcept;
  void count_locked_pieces(int& white_count, int& black_count) const noexcept;
};

#endif
