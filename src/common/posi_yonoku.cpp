#include <iostream>
#include <iomanip>
#include <cassert>
#include <algorithm>
#include <random>
#include "zdd_yonoku.hpp"
#include "posi_yonoku.hpp"

using namespace std;

// Internal locations: opponent hand 0..7, player hand 38..45.
// Board cell (column, row) is 14 + column + 5 * row, with both coordinates in 0..3.
// Other locations are padding; 99 denotes no ZDD object and must not index its array.
// ZDD object order; opponent hand 0..7, board 8..23, player hand 24..31.
constexpr unsigned char location_to_object_index[46] = {
    0, 1, 2, 3, 4, 5, 6, 7,
    99, 99, 99, 99, 99,
    99, 8, 9, 10, 11,
    99, 12, 13, 14, 15,
    99, 16, 17, 18, 19,
    99, 20, 21, 22, 23,
    99, 99, 99, 99, 99,
    24, 25, 26, 27, 28, 29, 30, 31
};

// Board codes: empty, W, B, WW, WB, BW, BB. Stack order is bottom then top.
// Only the top piece contributes to a connected component; height-two stacks are locked.
constexpr LocationInfo board_object_info[7] = {
     { 0, {'.', '.'} },
     { 1, {'W', '.'} },
     { 1, {'B', '.'} },
     { 2, {'W', 'W'} },
     { 2, {'W', 'B'} },
     { 2, {'B', 'W'} },
     { 2, {'B', 'B'} }
};

// Hand codes: empty, White, Black, hidden color (U).
// The hidden-color code is 3 here, whereas get_object_state_id() returns 7 for U.
constexpr LocationInfo hand_object_info[4] = {
     { 0, {'.', '.'} },
     { 1, {'W', '.'} },
     { 1, {'B', '.'} },
     { 1, {'U', '.'} }
};

// Initialize playable locations and the component-search workspace.
// Padding locations are not initialized here; callers must filter them through the mapping.
Position::Position() noexcept {
  for(int location_index = 0; location_index < 46; location_index++){
    if(location_to_object_index[location_index] < 32){
      m_locations[location_index] = board_object_info[0];
    }
  }
  for(int location_index = 0; location_index < 16; location_index++) m_component_visited[location_index] = 0;
}

// Legacy ID constructor retained unchanged; it does not skip padding locations.
// Current callers use the default constructor followed by load_configuration().
Position::Position(unsigned long long int configuration_id, const ZDD& zdd) noexcept {
  unsigned char object_state_ids[32];
  zdd.decode_configuration(configuration_id, object_state_ids, 32);
  for(int location_index = 0; location_index < 46; location_index++){
    unsigned int object_index = location_to_object_index[location_index];
    assert(object_index < 32 || object_index == 99);
    if(location_index >= 38) {
      assert(object_state_ids[object_index] < 4);
      m_locations[location_index] = hand_object_info[object_state_ids[object_index]];
    } else {
      assert(object_state_ids[object_index] < 7);
      m_locations[location_index] = board_object_info[object_state_ids[object_index]];
    }
  }
  for(int location_index = 0; location_index < 16; location_index++) m_component_visited[location_index] = 0;
}

// Decode a ZDD ID and fill all playable locations.
// The ZDD must match the caller's viewpoint and iteration; padding locations are skipped.
// This operation replaces the position and does not create an undo snapshot.
void Position::load_configuration(unsigned long long int configuration_id, const ZDD& zdd) noexcept {
  unsigned char object_state_ids[32];
  zdd.decode_configuration(configuration_id, object_state_ids, 32);
  
  for(int location_index = 0; location_index < 46; location_index++){
    unsigned int object_index = location_to_object_index[location_index];
    if(object_index < 32) {
      if(location_index >= 38) {
	assert(object_state_ids[object_index] < 4);
	m_locations[location_index] = hand_object_info[object_state_ids[object_index]];
      } else {
	assert(object_state_ids[object_index] < 7);
	m_locations[location_index] = board_object_info[object_state_ids[object_index]];
      }
    }
  }
}

// Load row n of the physical-board array using board-object codes.
// The caller supplies a valid row and initializes padding entries (normally to zero).
// This changes the whole stored position, including padding locations.
void Position::load_compatible_configuration(unsigned char compatible_boards[12][46], int configuration_index) noexcept {
  for(int location_index = 0; location_index < 46; location_index++) {
    assert(compatible_boards[configuration_index][location_index] < 7);
    m_locations[location_index] = board_object_info[compatible_boards[configuration_index][location_index]];
  }
}

// Use the first compatible physical board to build the opponent's information state.
// This modifies the position; restore it before using the original configuration again.
bool Position::opponent_has_hidden_information(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept {
  unsigned char opponent_compatible_boards[12][46] = {};
  load_compatible_configuration(compatible_boards, 0);
  switch_to_opponent_view();
  int opponent_belief_state_size = enumerate_compatible_configurations(opponent_compatible_boards, 1 - viewpoint, iteration);
  if(opponent_belief_state_size > 1) {
    return true;
  } else {
    return false;
  }
}

// Reinterpret the configuration from the other player's viewpoint.
// Swap the two eight-slot hands without rotating the board or swapping W/B colors.
// The caller separately flips the viewpoint argument (0 White, 1 Black).
void Position::switch_to_opponent_view() noexcept {
  LocationInfo opponent_hand_slot = board_object_info[0];
  LocationInfo player_hand_slot = board_object_info[0];
  int visible_piece_found = 0;
  for(int hand_index = 0; hand_index < 8; hand_index++) {
    opponent_hand_slot = m_locations[hand_index];
    player_hand_slot = m_locations[38 + hand_index];
    m_locations[hand_index] = player_hand_slot;
    m_locations[38 + hand_index] = opponent_hand_slot;
  }
  for(int hand_index = 0; hand_index < 8; hand_index++) {
    if(m_locations[38 + hand_index].pieces[0] == '.') continue;
    if(visible_piece_found == 1) {
      m_locations[38 + hand_index] = hand_object_info[3];
    }
    if(visible_piece_found == 0 && m_locations[38 + hand_index].pieces[0] != '.') {
      visible_piece_found = 1;
    }
  }
}

// Preserve the first nonempty player-hand slot in increaing internal index order.
// It is the next piece to be placed; later player-hand colors become U.
// Empty slots and the opponent hand are unchanged.
void Position::hide_player_hand_colors() noexcept {
  int visible_piece_found = 0;
  for(int hand_index = 0; hand_index < 8; hand_index++) {
    if(m_locations[38 + hand_index].pieces[0] == '.') continue;
    if(visible_piece_found == 1) {
      m_locations[38 + hand_index] = hand_object_info[3];
    }
    if(visible_piece_found == 0 && m_locations[38 + hand_index].pieces[0] != '.') {
      visible_piece_found = 1;
    }
  }
}

// Print opponent and player hands, then the board with bottom/top pieces per cell.
// The player hand is printed in reverse internal order.
void Position::print() const noexcept {
  for(int row_or_hand_index = 0; row_or_hand_index < 8; row_or_hand_index++) {
    cout << m_locations[row_or_hand_index].pieces[0];
  }
  cout << "\n";
  for(int row_or_hand_index = 45; row_or_hand_index > 37; row_or_hand_index--) {
    cout << m_locations[row_or_hand_index].pieces[0];
  }
  cout << "\n";
  cout << "   _______________\n";
  for(int row_or_hand_index = 0; row_or_hand_index < 4; row_or_hand_index++){
    cout << "   " << "|" << " ";
    for(int column = 0; column < 4; column++){
      cout << m_locations[14 + 5 * row_or_hand_index + column].pieces[0] << m_locations[14 + 5 * row_or_hand_index + column].pieces[1]
                << " ";
    }
        cout << "|\n";
  }
  cout << "   ^^^^^^^^^^^^^^^" << endl;
}

// Four orthogonal board steps and a zero step for choosing not to move.
constexpr int movement_offsets[5] = {-5, -1, 0, 1, 5};

// Preserve action ordering: place a piece, then enumerate optional board moves.
// iteration counts completed turns: even means White moves, odd means Black moves.
// viewpoint identifies the visible-information perspective, not necessarily the mover.
// This function fills actions without modifying the board; terminal_result resets scratch state.
int Position::generate_legal_actions(Action actions[1000], int viewpoint, int iteration) noexcept {
  assert(viewpoint == 0 || viewpoint == 1);
  assert(iteration >= 0 && iteration <= 15);
  
  int terminal_status = terminal_result(viewpoint, iteration);

  if(terminal_status == 2) {
    return -1;
  } else if(terminal_status == 3) {
    return -2;
  } else if(terminal_status == 1) {
    return -3;
  }
  
  int action_count = 0;
  int hand_source = -1;
  int no_movement_emitted;
  
  if(iteration % 2 == viewpoint) {
    for(int hand_index = 38; hand_index < 46; hand_index++) {
      if(m_locations[hand_index].height == 1) {
	hand_source = hand_index;
	assert(hand_source >= 38 && 46 > hand_source);
	break;
      }
    }
  } else {
    for(int hand_index = 0; hand_index < 8; hand_index++) {
      if(m_locations[hand_index].height == 1) {
	hand_source = hand_index;
	assert(hand_source >= 0 && 8 > hand_source);
	break;
      }
    }
  }

  // This counter spans the placement loop in the existing implementation.
  // Its scope is preserved here; it is not a per-placement counter.
  int generated_move_count = 0;

  for(int placement_index = 14; placement_index < 33; placement_index++){
    if (location_to_object_index[placement_index] == 99) continue;
    if (m_locations[placement_index].height >= 1) continue;
    // A zero-offset move is the same no-movement action for any source piece.
    // Emit is at most once for this placement destination.
    no_movement_emitted = 0;
    
    for(int move_source_index = 14; move_source_index < 33; move_source_index++) {
      if (location_to_object_index[move_source_index] == 99) continue;
      if (m_locations[move_source_index].height == 2) continue;
      if (m_locations[move_source_index].height == 0) continue;
      if (move_source_index == placement_index) continue;
      assert(m_locations[move_source_index].height == 1);
      
      for(int direction_index = 0; direction_index < 5; direction_index++) {
	int direction_offset = movement_offsets[direction_index];
	assert(move_source_index + direction_offset >= 0 && move_source_index + direction_offset <= 45);

	// Reject padding and locked destinations. Hand sources 0 and 38 mark the first placement by each player, when board movement is not allowed.
	if(location_to_object_index[move_source_index + direction_offset] == 99 || m_locations[move_source_index + direction_offset].height == 2
	   || hand_source == 0 || hand_source == 38 || (no_movement_emitted == 1 && direction_offset == 0))
	  continue;
	generated_move_count++;
	if(direction_offset == 0) no_movement_emitted = 1;
	assert(action_count < 1000);
	actions[action_count++] = { hand_source, placement_index, move_source_index, move_source_index + direction_offset };
      }
    }
    assert(action_count < 1000);
    if(generated_move_count == 0) actions[action_count++] = { hand_source, placement_index, 100, 100 };
  }
  assert(action_count < 1000);
  return action_count;
}

// Translate bottom/top piece characters into a physical-board object code.
// U is code 7 here; it is translated to the hand-specific code by get_zdd_id().
int Position::get_object_state_id(const LocationInfo& location) noexcept {
  int object_state_id = -1;
  if(location.pieces[0] == '.' && location.pieces[1] == '.') {
    object_state_id = 0;
  } else if(location.pieces[0] == 'W' && location.pieces[1] == '.') {
    object_state_id = 1;
  } else if(location.pieces[0] == 'B' && location.pieces[1] == '.') {
    object_state_id = 2;
  } else if(location.pieces[0] == 'W' && location.pieces[1] == 'W') {
    object_state_id = 3;
  } else if(location.pieces[0] == 'W' && location.pieces[1] == 'B') {
    object_state_id = 4;
  } else if(location.pieces[0] == 'B' && location.pieces[1] == 'W') {
    object_state_id = 5;
  } else if(location.pieces[0] == 'B' && location.pieces[1] == 'B') {
    object_state_id = 6;
  } else if(location.pieces[0] == 'U' && location.pieces[1] == '.') {
    object_state_id = 7;
  }
  return object_state_id;
}

// Enumerate physical color assignments consistent with the current information.
// Known pieces and their stack order stay fixed; only hidden player-hand colors vary.
// Both colors hand eith pieces in total. so visible counts determine hidden totals.
// The two four-slot hand groups impose additional restrictions on color assignments.
// The largest case implemented bellow one slot in each group (up to 3 * 4 rows).
// The caller supplies capacity for 12 rows, zero-initializes it, and uses only returned rows.
// This function reads the position; it does not replace it.
int Position::enumerate_compatible_configurations(unsigned char compatible_boards[12][46], int viewpoint, int iteration) noexcept {
  assert(0 <= iteration && iteration < 16);
  assert(0 <= viewpoint && viewpoint <= 1);
  int unknown_piece_count = 0;
  int hidden_black_count = 0;
  int hidden_white_count = 0;
  int unknown_found = 0;
  int first_unknown_location = -1;
  int compatible_configuration_count = 0;
  for(int candidate_index = 0; candidate_index < 46; candidate_index++) {
    if(get_object_state_id(m_locations[candidate_index]) == 0 || location_to_object_index[candidate_index] > 31) continue;
    if(get_object_state_id(m_locations[candidate_index]) == 1) {
      hidden_white_count += 1;
    } else if(get_object_state_id(m_locations[candidate_index]) == 2) {
      hidden_black_count += 1;
    } else if(get_object_state_id(m_locations[candidate_index]) == 3) {
      hidden_white_count += 2;
    } else if(get_object_state_id(m_locations[candidate_index]) == 4 || get_object_state_id(m_locations[candidate_index]) == 5) {
      hidden_black_count += 1;
      hidden_white_count += 1;
    } else if(get_object_state_id(m_locations[candidate_index]) == 6) {
      hidden_black_count += 2;
    } else if(get_object_state_id(m_locations[candidate_index]) == 7) {
      unknown_piece_count++;
      if(unknown_found == 0) {
	unknown_found = 1;
	first_unknown_location = candidate_index;
      }
    }
  }
  // The variables above counted visible pieces; now convert them to hidden totals.
  hidden_black_count = 8 - hidden_black_count;
  hidden_white_count = 8 - hidden_white_count;
  assert(hidden_black_count >= 0 && hidden_black_count <= 8);
  assert(hidden_white_count >= 0 && hidden_white_count <= 8);
  if(viewpoint == 0) {

    // In the final two layers, the compatible configuration is already determined.
    if(iteration >= 14) {
      for(int candidate_index = 0; candidate_index < 46; candidate_index++) {
	if(location_to_object_index[candidate_index] > 31) continue;
	assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	assert(0 <= candidate_index && candidate_index < 46);
	compatible_boards[compatible_configuration_count][candidate_index] = get_object_state_id(m_locations[candidate_index]);
      }
      compatible_configuration_count++;
    } else {
      if(hidden_black_count == 1) {

	// Hidden slots extend into the first four-slot player-hand group.
	if(first_unknown_location < 42) {
	  for(int candidate_index = 0; candidate_index < 4; candidate_index++) {
	    for(int slot_index = 0; slot_index < 42; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      if(get_object_state_id(m_locations[slot_index]) == 7) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][slot_index] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	      }
	    }
	    for(int slot_index = 0; slot_index < 4; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	} else {
	  for(int candidate_index = 0; candidate_index < unknown_piece_count; candidate_index++) {
	    for(int slot_index = 0; slot_index < first_unknown_location; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	    }
	    for(int slot_index = 0; slot_index < unknown_piece_count; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
	// Place one hidden Black piece in each of the two hand groups.
      } else if(hidden_black_count == 2) {
	for(int first_group_choice = 0; first_group_choice < 42 - first_unknown_location; first_group_choice++) {
	  for(int candidate_index = 0; candidate_index < 4; candidate_index++) {
	    for(int slot_index = 0; slot_index < first_unknown_location; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	    }
	    for(int slot_index = 0; slot_index < 42 - first_unknown_location; slot_index++) {
	      if(slot_index == first_group_choice) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 1;
	      }
	    }
	    for(int slot_index = 0; slot_index < 4; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
      } else {
	for(int candidate_index = 0; candidate_index < 46; candidate_index++) {
	  if(location_to_object_index[candidate_index] > 31) continue;
	  if(get_object_state_id(m_locations[candidate_index]) == 7) {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][candidate_index] = 1;
	  } else {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][candidate_index] = get_object_state_id(m_locations[candidate_index]);
	  }
	}
	compatible_configuration_count++;
      }
    }
  } else {

    // In the final two layers, the compatible configuration is already determined.
    if(iteration >= 14) {
      for(int candidate_index = 0; candidate_index < 46; candidate_index++) {
	if(location_to_object_index[candidate_index] > 31) continue;
	assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	compatible_boards[compatible_configuration_count][candidate_index] = get_object_state_id(m_locations[candidate_index]);
      }
      compatible_configuration_count++;
    } else {
      if(hidden_white_count == 1) {

	// Hidden slots extend into the first four-slot player-hand group.
	if(first_unknown_location < 42) {
	  for(int candidate_index = 0; candidate_index < 4; candidate_index++) {
	    for(int slot_index = 0; slot_index < 42; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      if(get_object_state_id(m_locations[slot_index]) == 7) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][slot_index] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	      }
	    }
	    for(int slot_index = 0; slot_index < 4; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	} else {
	  for(int candidate_index = 0; candidate_index < unknown_piece_count; candidate_index++) {
	    for(int slot_index = 0; slot_index < first_unknown_location; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	    }
	    for(int slot_index = 0; slot_index < unknown_piece_count; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
	// Symmetric case: place one hidden White piece in each hand group.
      } else if(hidden_white_count == 2) {
	for(int first_group_choice = 0; first_group_choice < 42 - first_unknown_location; first_group_choice++) {
	  for(int candidate_index = 0; candidate_index < 4; candidate_index++) {
	    for(int slot_index = 0; slot_index < first_unknown_location; slot_index++) {
	      if(location_to_object_index[slot_index] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][slot_index] = get_object_state_id(m_locations[slot_index]);
	    }
	    for(int slot_index = 0; slot_index < 42 - first_unknown_location; slot_index++) {
	      if(slot_index == first_group_choice) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + first_unknown_location >= 0 && slot_index + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][slot_index + first_unknown_location] = 2;
	      }
	    }
	    for(int slot_index = 0; slot_index < 4; slot_index++) {
	      if(slot_index == candidate_index) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(slot_index + 42 >= 0 && slot_index + 42 <= 45);
		compatible_boards[compatible_configuration_count][slot_index + 42] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
      } else {
	for(int candidate_index = 0; candidate_index < 46; candidate_index++) {
	  if(location_to_object_index[candidate_index] > 31) continue;
	  if(get_object_state_id(m_locations[candidate_index]) == 7) {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][candidate_index] = 2;
	  } else {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][candidate_index] = get_object_state_id(m_locations[candidate_index]);
	  }
	}
	compatible_configuration_count++;
      }
    }
  }
  return compatible_configuration_count;
}

// Encode the current information state using the supplied viewpoint/layer ZDD.
// Call hide_player_hand_colors() or switch_to_opponent_view() when projecting a physical board.
// The caller must ensure that the configuration belongs to the supplied ZDD.
unsigned long long int Position::get_zdd_id(const ZDD& zdd) const noexcept {
  unsigned char object_state_ids[32] = {};
  int object_index = 0;
  for(int location_index = 0; location_index < 46; location_index++) {
    if(location_to_object_index[location_index] > 31) continue;
    if(location_index < 38) {
      if(m_locations[location_index].pieces[0] == board_object_info[0].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[0].pieces[1]
	 && m_locations[location_index].height == board_object_info[0].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 0;
      } else if(m_locations[location_index].pieces[0] == board_object_info[1].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[1].pieces[1]
		&& m_locations[location_index].height == board_object_info[1].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 1;
      } else if(m_locations[location_index].pieces[0] == board_object_info[2].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[2].pieces[1]
		&& m_locations[location_index].height == board_object_info[2].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 2;
      } else if(m_locations[location_index].pieces[0] == board_object_info[3].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[3].pieces[1]
		&& m_locations[location_index].height == board_object_info[3].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 3;
      } else if(m_locations[location_index].pieces[0] == board_object_info[4].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[4].pieces[1]
		&& m_locations[location_index].height == board_object_info[4].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 4;
      } else if(m_locations[location_index].pieces[0] == board_object_info[5].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[5].pieces[1]
		&& m_locations[location_index].height == board_object_info[5].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 5;
      } else if(m_locations[location_index].pieces[0] == board_object_info[6].pieces[0] && m_locations[location_index].pieces[1] == board_object_info[6].pieces[1]
		&& m_locations[location_index].height == board_object_info[6].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 6;
      }
      object_index++;
    } else {
      if(m_locations[location_index].pieces[0] == hand_object_info[0].pieces[0] && m_locations[location_index].pieces[1] == hand_object_info[0].pieces[1]
	 && m_locations[location_index].height == hand_object_info[0].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 0;
      } else if(m_locations[location_index].pieces[0] == hand_object_info[1].pieces[0] && m_locations[location_index].pieces[1] == hand_object_info[1].pieces[1]
		&& m_locations[location_index].height == hand_object_info[1].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 1;
      } else if(m_locations[location_index].pieces[0] == hand_object_info[2].pieces[0] && m_locations[location_index].pieces[1] == hand_object_info[2].pieces[1]
		&& m_locations[location_index].height == hand_object_info[2].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 2;
      } else if(m_locations[location_index].pieces[0] == hand_object_info[3].pieces[0] && m_locations[location_index].pieces[1] == hand_object_info[3].pieces[1]
		&& m_locations[location_index].height == hand_object_info[3].height) {
	assert(object_index >= 0 && object_index <= 31);
	object_state_ids[object_index] = 3;
      }
      object_index++;
    }
  }
  return zdd.encode_configuration(object_state_ids, 32);
}

// Legacy movement helper, not the legal-action generator used by current analysis.
// Retained unchanged; its eight-direction loop exceeds the five-element offset table.
// Do not use it as a substitute for generate_legal_actions().
bool Position::has_legacy_white_move() const noexcept {
  for(int location_index = 7; location_index < 42; location_index++){
    if (location_to_object_index[location_index] == 99) continue;
    
    if(m_locations[location_index].height >= 1 && m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'W') {
      if(location_index >= 37) return true;
      for(int direction_index = 0; direction_index < 8; direction_index++) {
	int direction_offset = movement_offsets[direction_index];
	if(location_to_object_index[location_index + direction_offset] == 99 || m_locations[location_index + direction_offset].height == 3) continue;
	return true;
	assert(m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'W');
      }
    }
  }
  return false;
}

// Flood-fill orthogonally connected top pieces of the requested color using board coordinates.
// m_component_visited prevents double counting; reset it before an independent search.
// This helper modifies only the component-search workspace.
int Position::count_connected_pieces(int column, int row, int color) noexcept {
  assert(column >= -1 && column <= 4);
  assert(row >= -1 && row <= 4);
  assert(color == 'W' || color == 'B');
  if(column == -1 || column == 4 || row == -1 || row == 4) return 0;
  int object_index = 14 + column + 5 * row;
  assert(object_index >= 0 && object_index <= 45);
  assert(column + 4 * row >= 0 && column + 4 * row <= 15);
  if(m_locations[object_index].pieces[0] == '.') return 0;
  assert(m_locations[object_index].height - 1 >= 0 && m_locations[object_index].height - 1 <= 1);
  if(m_locations[object_index].pieces[m_locations[object_index].height - 1] != color) return 0;
  if(m_component_visited[column + 4 * row] == 1) return 0;
  m_component_visited[column + 4 * row] = 1;
  return 1 + count_connected_pieces(column + 1, row, color) + count_connected_pieces(column, row + 1, color) + count_connected_pieces(column - 1, row, color) + count_connected_pieces(column, row - 1, color);
}

// Check components touching first_location or second_location (internal location indices).
// Return 1 for White, 2 for Black, or 0 if neither checked component has size >= 4.
// This is a local component helper, not a viewpoint-relative terminal test.
int Position::check_placement_component(int first_location, int second_location) noexcept {
  int component_size;
  for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;
  if(first_location == 100 || second_location == 100) return 0;
  
  component_size = count_connected_pieces((first_location - 14) % 5, (first_location - 14) / 5, m_locations[first_location].pieces[m_locations[first_location].height - 1]);
  if(component_size >= 4) {
    if(m_locations[first_location].pieces[m_locations[first_location].height - 1] == 'W') {
      return 1;
    } else if(m_locations[first_location].pieces[m_locations[first_location].height - 1] == 'B') {
      return 2;
    }
  } else {
    for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;
  }
  component_size = count_connected_pieces((second_location - 14) % 5, (second_location - 14) / 5, m_locations[second_location].pieces[m_locations[second_location].height - 1]);
  if(component_size >= 4) {
    if(m_locations[second_location].pieces[m_locations[second_location].height - 1] == 'W') {
      return 1;
    } else if(m_locations[second_location].pieces[m_locations[second_location].height - 1] == 'B') {
      return 2;
    }
  }
  return 0;
}

// Inspect the current board without applying an action; iteration is the next turn.
// Components use top-piece colors, and a size of at least four meets the win condition.
// If both colors qualify, the next mover wins in this pre-action position.
// Results 2/3 mean win/loss for viewpoint, not for the player to move.
// This test does not return a full-board draw; apply_action() handles the final placement.
int Position::terminal_result(int viewpoint, int iteration) noexcept {
  int row, column;
  int component_size, outcome;
  int white_component_found = 0;
  int black_component_found = 0;
  
  for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;
  for(row = 0; row < 4; row++) {
    for(column = 0; column < 4; column++) {
      assert(14 + column + 5 * row >= 0 && 14 + column + 5 * row <= 45);
      if(m_locations[14 + column + 5 * row].height == 0) {
	continue;
      }
      if(m_component_visited[column + 4 * row] == 1) continue;
      assert(14 + column + 5 * row >= 0 && 14 + column + 5 * row <= 45);
      component_size = count_connected_pieces(column, row, m_locations[14 + column + 5 * row].pieces[m_locations[14 + column + 5 * row].height - 1]);
      if(component_size >= 4 && m_locations[14 + column + 5 * row].pieces[m_locations[14 + column + 5 * row].height - 1] == 'W') {
	white_component_found = 1;
      } else if(component_size >= 4 && m_locations[14 + column + 5 * row].pieces[m_locations[14 + column + 5 * row].height - 1] == 'B') {
	black_component_found = 1;
      }
      if(white_component_found == 1 && black_component_found == 1) break;
    }
  }
  if(viewpoint == 0) {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) outcome = 2;
      else outcome = 3;
    } else if(white_component_found == 1 && black_component_found == 0) {
      outcome = 2;
    } else if(white_component_found == 0 && black_component_found == 1) {
      outcome = 3;
    } else {
      return 0;
    }
  } else {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) outcome = 3;
      else outcome = 2;
    } else if(white_component_found == 1 && black_component_found == 0) {
      outcome = 3;
    } else if(white_component_found == 0 && black_component_found == 1) {
      outcome = 2;
    } else {
      outcome = 0;
    }
  }
  
  return outcome;
}

// Test the two final hand slots only; this is not a scan of every hand slot.
bool Position::are_hand_endpoints_empty() noexcept {
  if(m_locations[7].pieces[0] == '.' && m_locations[45].pieces[0] == '.') return true;
  else return false;
}

// Legacy consistency checker, not used by the current analysis.
// Its ranges and empty-slot indexing need review before use with the current representation.
bool Position::check_legacy_configuration() noexcept {
  int white_count = 0;
  int black_count = 0;
  int first_opponent_group_white_count = 0, second_opponent_group_white_count = 0,
    first_player_group_white_count = 0, second_player_group_white_count = 0;
  int first_opponent_group_black_count = 0, second_opponent_group_black_count = 0,
    first_player_group_black_count = 0, second_player_group_black_count = 0;
  int nonempty_hand_slot_seen = 0;
  
  for(int location_index = 0; location_index < 8; location_index++) {
    if(m_locations[location_index].height == 0 && (m_locations[location_index].pieces[0] != '.' || m_locations[location_index].pieces[1] != '.')) return false;
    if(nonempty_hand_slot_seen == 1 && m_locations[location_index].pieces[m_locations[location_index].height - 1] == '.') return false;
    if(m_locations[location_index].height >= 1) {
      nonempty_hand_slot_seen = 1;
      if(m_locations[location_index].height >= 2) return false;
      if(m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'W') {
	if(location_index < 4) first_opponent_group_white_count++;
	else second_opponent_group_white_count++;
	white_count++;
	if(first_opponent_group_white_count >= 2 || second_opponent_group_white_count >= 2) return false;
      } else if(m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'B') {
	if(location_index < 4) first_opponent_group_black_count++;
	else second_opponent_group_black_count++;
	black_count++;
	if(first_opponent_group_black_count >= 4 || second_opponent_group_black_count >= 4) return false;
      }
    }
  }
  nonempty_hand_slot_seen = 0;
  for(int location_index = 8; location_index < 16; location_index++) {
    if(m_locations[location_index].height == 0 && (m_locations[location_index].pieces[0] != '.' || m_locations[location_index].pieces[1] != '.')) return false;
    if(nonempty_hand_slot_seen == 1 && m_locations[location_index].pieces[m_locations[location_index].height - 1] == '.') return false;
    if(m_locations[location_index].height >= 1) {
      nonempty_hand_slot_seen = 1;
      if(m_locations[location_index].height >= 2) return false;
      if(m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'W') {
	if(location_index < 12) first_player_group_white_count++;
	else second_player_group_white_count++;
	white_count++;
	if(first_player_group_white_count >= 4 || second_player_group_white_count >= 4) return false;
      } else if(m_locations[location_index].pieces[m_locations[location_index].height - 1] == 'B') {
	if(location_index < 12) first_player_group_black_count++;
	else second_player_group_black_count++;
	black_count++;
	if(first_player_group_black_count >= 2 || second_player_group_black_count >= 2) return false;
      }
    }
  }

  if(white_count >= 9 || black_count >= 9) return false;
  if(first_opponent_group_white_count + second_opponent_group_white_count + first_opponent_group_black_count + second_opponent_group_black_count <
     first_player_group_white_count + second_player_group_white_count + first_player_group_black_count + second_player_group_black_count)
    return false;
  if(first_opponent_group_white_count + second_opponent_group_white_count + first_opponent_group_black_count + second_opponent_group_black_count >
     first_player_group_white_count + second_player_group_white_count + first_player_group_black_count + second_player_group_black_count + 1)
    return false;
  
  for(int location_index = 22; location_index < 41; location_index++) {
    if(location_to_object_index[location_index] == 99) continue;
    if(m_locations[location_index].height == 0 && (m_locations[location_index].pieces[0] != '.' || m_locations[location_index].pieces[1] != '.')) return false;
    if(m_locations[location_index].height >= 1) {
      if(m_locations[location_index].pieces[0] == '.') return false;
      if(m_locations[location_index].height >= 3) return false;
      if(m_locations[location_index].pieces[0] == 'W') white_count++;
      if(m_locations[location_index].pieces[1] == 'W') white_count++;
      if(m_locations[location_index].pieces[0] == 'B') black_count++;
      if(m_locations[location_index].pieces[1] == 'B') black_count++;
      if(white_count >= 9 || black_count >= 9) return false;
    }
  }

  if(white_count + black_count != 16) return false;
  return true;
}

// Apply the supplied action in place; no undo snapshot is kept.
// The caller provides a legal action and a physical board with resolved piece colors.
// iteration identifies the turn being played, and viewpoint selects the result perspective.
// Reload a saved compatible configuration before evaluation another action.
int Position::apply_action(const Action& action, int viewpoint, int iteration) noexcept {
  int placement_component_size = -100;
  int post_move_component_size = -100;
  int black_component_found = 0;
  int white_component_found = 0;
  char placed_color = 'a';
  
  for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;    
  
  if(action.hand_source != 100 && action.placement_destination != 100) {
    assert(action.hand_source >= 0 && action.hand_source <= 45);
    assert(action.placement_destination >= 0 && action.placement_destination <= 45);
    m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height] =
      m_locations[action.hand_source].pieces[m_locations[action.hand_source].height - 1];
    m_locations[action.placement_destination].height++;
    m_locations[action.hand_source].pieces[m_locations[action.hand_source].height - 1] = '.';
    m_locations[action.hand_source].height--;
    if(iteration > 0) {
      placement_component_size =
	count_connected_pieces((action.placement_destination - 14) % 5, (action.placement_destination - 14) / 5,
			       m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1]);
      if(placement_component_size >= 4) {
	if(m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1] == 'W') {
	  white_component_found = 1;
	} else if(m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1] == 'B') {
	  black_component_found = 1;
	}
	assert(action.placement_destination >= 0 && action.placement_destination <= 45);
	placed_color = m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1];
      }
      for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;
    }
  }

  // Movement may preserve, break, cover, or create a component made by placement.
  // Recheck the affected top pieces before choosing the final outcome.
  if(action.move_source != 100 && action.move_destination != 100) {
    assert(action.move_source >= 0 && action.move_source <= 45);
    assert(action.move_destination >= 0 && action.move_destination <= 45);
    m_locations[action.move_destination].pieces[m_locations[action.move_destination].height] = m_locations[action.move_source].pieces[m_locations[action.move_source].height - 1];
    m_locations[action.move_destination].height++;
    m_locations[action.move_source].pieces[m_locations[action.move_source].height - 1] = '.';
    m_locations[action.move_source].height--;
    if(iteration > 0) {
      // No component qualified at placement: inspect the movement destination.
      if(white_component_found == 0 && black_component_found == 0) {
	post_move_component_size =
	  count_connected_pieces((action.move_destination - 14) % 5, (action.move_destination - 14) / 5,
				 m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]);
	if(post_move_component_size >= 4) {
	  assert(action.move_destination >= 0 && action.move_destination <= 45);
	  if(m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1] == 'W') {
	    white_component_found = 1;
	  } else if(m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1] == 'B') {
	    black_component_found = 1;
	  }
	}
      } else {
	assert(action.placement_destination >= 0 && action.placement_destination <= 45);
	post_move_component_size =
	  count_connected_pieces((action.placement_destination - 14) % 5, (action.placement_destination - 14) / 5,
				 m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1]);
	if(post_move_component_size >= 4 && placed_color == m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1]) {
	  int destination_component_size =
	    count_connected_pieces((action.move_destination - 14) % 5, (action.move_destination - 14) / 5,
				   m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]);
	  if(destination_component_size >= 4 && placed_color != m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]) {
	    white_component_found = 1;
	    black_component_found = 1;
	  }
	}
	if(post_move_component_size >= 4 && placed_color != m_locations[action.placement_destination].pieces[m_locations[action.placement_destination].height - 1]) {
	  assert(action.placement_destination == action.move_destination);
	  if(placed_color == 'W') {
	    white_component_found = 0;
	    black_component_found = 1;
	  } else {
	    white_component_found = 1;
	    black_component_found = 0;
	  }
	}
	if(post_move_component_size < 4) {
	  white_component_found = 0;
	  black_component_found = 0;
	  for(int cell_index = 0; cell_index < 16; cell_index++) m_component_visited[cell_index] = 0;
	  assert(action.move_destination >= 0 && action.move_destination <= 45);
	  post_move_component_size =
	    count_connected_pieces((action.move_destination - 14) % 5, (action.move_destination - 14) / 5,
				   m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]);
	  if(post_move_component_size >= 4) {
	    assert(action.move_destination >= 0 && action.move_destination <= 45);
	    if(m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1] == 'W') {
	      white_component_found = 1;
	    } else if(m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1] == 'B') {
	      black_component_found = 1;
	    }
	  }
	}
      }
    }
  }

  // Here iteration is the mover's turn: if both colors qualify, that mover loses.
  // If neither qualifies after the last placement (iteration 15), return draw (10).
  if(viewpoint == 0) {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) return 3;
      else return 2;
    } else if(white_component_found == 1 && black_component_found == 0) {
      return 2;
    } else if(white_component_found == 0 && black_component_found == 1) {
      return 3;
    } else {
      if(iteration == 15) {
	return 10;
      } else {
	return 0;
      }
    }
  } else {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) return 2;
      else return 3;
    } else if(white_component_found == 1 && black_component_found == 0) {
      return 3;
    } else if(white_component_found == 0 && black_component_found == 1) {
      return 2;
    } else {
      if(iteration == 15) {
	return 10;
      } else {
	return 0;
      }
    }
  }
}

// Count bottom pieces covered by another piece; the upper piece is not counted.
// The output parameters count White and Black separately across the 4-by-4 board.
void Position::count_locked_pieces(int& white_count, int& black_count) const noexcept {
  white_count = 0;
  black_count = 0;

  for(int row = 0; row < 4; row++) {
    for(int col = 0; col < 4; col++) {

      const int location_index = 14 + 5 * row + col;
      if(m_locations[location_index].pieces[1] == '.') {
	continue;
      }

      if(m_locations[location_index].pieces[0] == 'W') {
	white_count++;
      }
      else if(m_locations[location_index].pieces[0] == 'B') {
	black_count++;
      }
      else {
	assert(false);
      }
    }
  }
}
