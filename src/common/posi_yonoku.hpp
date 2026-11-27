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

// The player hand is the hand whose later colors are hidden in this information state.
// It is not necessarily the hand of the player to move; iteration parity selects the mover.
class Position {
private:
  LocationInfo m_locations[46];   // Playable cells and hands with padding between regions.
  int m_component_visited[16];   // Scratch marks for connected-component searches.
public:
  Position() noexcept;
  Position(unsigned long long int configuration_id, const ZDD& zdd) noexcept;
  void load_configuration(unsigned long long int configuration_id, const ZDD& zdd) noexcept;
  // Reconstruct one physical board from the compatible-board array.
  void load_compatible_configuration(unsigned char compatible_boards[12][46], int configuration_index) noexcept;
  // Swap hands and hide the new player hand colors.
  void switch_to_opponent_view() noexcept;
  // Keep the next nonempty player-hand piece visible and hide later colors.
  void hide_player_hand_colors() noexcept;
  void print() const noexcept;
  // iteration is the next turn (even White, odd Black); viewpoint is 0 White or 1 Black.
  // Return an action count, or -1 viewpoint win, -2 viewpoint loss, -3 unknown.
  int generate_legal_actions(Action actions[1000], int viewpoint, int iteration) noexcept;
  unsigned long long int get_zdd_id(const ZDD& zdd) const noexcept;
  int get_object_state_id(const LocationInfo& location) noexcept;
  // Fill up to 12 compatible physical boards for this viewpoint and iteration.
  int enumerate_compatible_configurations(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept;
  // This probe changes the stored position to an opponent-view configuration.
  bool opponent_has_hidden_information(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept;
  // Legacy declaration with no implementation in this repository; not used by current callers.
  void set_unknown(int location_index) noexcept;
  // Legacy helpers retained for compatibility; not used by the current analysis.
  bool has_legacy_white_move() const noexcept;
  int count_connected_pieces(int column, int row, int color) noexcept;
  int check_placement_component(int first_location, int second_location) noexcept;
  bool are_hand_endpoints_empty() noexcept;
  bool check_legacy_configuration() noexcept;
  // Modify the position in place; the caller must reload it before trying another action.
  // Return 0 ongoing, 2 viewpoint win, 3 viewpoint loss, or 10 draw.
  int apply_action(const Action& action, int viewpoint, int iteration) noexcept;
  // Return 0 ongoing, 2 viewpoint win, or 3 viewpoint loss.
  int terminal_result(int viewpoint, int iteration) noexcept;
  void count_locked_pieces(int& white_count, int& black_count) const noexcept;
};

#endif
