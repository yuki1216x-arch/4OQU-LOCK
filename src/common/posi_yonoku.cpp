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
  for(int loc = 0; loc < 46; loc++){
    if(location_to_object_index[loc] < 32){
      m_locations[loc] = board_object_info[0];
    }
  }
  for(int loc = 0; loc < 16; loc++) m_component_visited[loc] = 0;
}

// Legacy ID constructor retained unchanged; it does not skip padding locations.
// Current callers use the default constructor followed by load_configuration().
Position::Position(unsigned long long int x, const ZDD& zdd) noexcept {
  unsigned char array_objid[32];
  zdd.decode_configuration(x, array_objid, 32);
  for(int loc = 0; loc < 46; loc++){
    unsigned int locid = location_to_object_index[loc];
    assert(locid < 32 || locid == 99);
    if(loc >= 38) {
      assert(array_objid[locid] < 4);
      m_locations[loc] = hand_object_info[array_objid[locid]];
    } else {
      assert(array_objid[locid] < 7);
      m_locations[loc] = board_object_info[array_objid[locid]];
    }
  }
  for(int loc = 0; loc < 16; loc++) m_component_visited[loc] = 0;
}

// Decode a ZDD ID and fill all playable locations.
// The ZDD must match the caller's viewpoint and iteration; padding locations are skipped.
// This operation replaces the position and does not create an undo snapshot.
void Position::load_configuration(unsigned long long int x, const ZDD& zdd) noexcept {
  unsigned char array_objid[32];
  zdd.decode_configuration(x, array_objid, 32);
  
  for(int loc = 0; loc < 46; loc++){
    unsigned int locid = location_to_object_index[loc];
    if(locid < 32) {
      if(loc >= 38) {
	assert(array_objid[locid] < 4);
	m_locations[loc] = hand_object_info[array_objid[locid]];
      } else {
	assert(array_objid[locid] < 7);
	m_locations[loc] = board_object_info[array_objid[locid]];
      }
    }
  }
}

// Load row n of the physical-board array using board-object codes.
// The caller supplies a valid row and initializes padding entries (normally to zero).
// This changes the whole stored position, including padding locations.
void Position::load_compatible_configuration(unsigned char compatible_boards[12][46], int n) noexcept {
  for(int i = 0; i < 46; i++) {
    assert(compatible_boards[n][i] < 7);
    m_locations[i] = board_object_info[compatible_boards[n][i]];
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
  LocationInfo a = board_object_info[0];
  LocationInfo b = board_object_info[0];
  int flg_unk = 0;
  for(int i = 0; i < 8; i++) {
    a = m_locations[i];
    b = m_locations[38 + i];
    m_locations[i] = b;
    m_locations[38 + i] = a;
  }
  for(int i = 0; i < 8; i++) {
    if(m_locations[38 + i].pieces[0] == '.') continue;
    if(flg_unk == 1) {
      m_locations[38 + i] = hand_object_info[3];
    }
    if(flg_unk == 0 && m_locations[38 + i].pieces[0] != '.') {
      flg_unk = 1;
    }
  }
}

// Preserve the first nonempty player-hand slot in increaing internal index order.
// It is the next piece to be placed; later player-hand colors become U.
// Empty slots and the opponent hand are unchanged.
void Position::hide_player_hand_colors() noexcept {
  int flg_unk = 0;
  for(int i = 0; i < 8; i++) {
    if(m_locations[38 + i].pieces[0] == '.') continue;
    if(flg_unk == 1) {
      m_locations[38 + i] = hand_object_info[3];
    }
    if(flg_unk == 0 && m_locations[38 + i].pieces[0] != '.') {
      flg_unk = 1;
    }
  }
}

// Print opponent and player hands, then the board with bottom/top pieces per cell.
// The player hand is printed in reverse internal order.
void Position::print() const noexcept {
  for(int i = 0; i < 8; i++) {
    cout << m_locations[i].pieces[0];
  }
  cout << "\n";
  for(int i = 45; i > 37; i--) {
    cout << m_locations[i].pieces[0];
  }
  cout << "\n";
  cout << "   _______________\n";
  for(int i = 0; i < 4; i++){
    cout << "   " << "|" << " ";
    for(int j = 0; j < 4; j++){
      cout << m_locations[14 + 5 * i + j].pieces[0] << m_locations[14 + 5 * i + j].pieces[1]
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
  
  int bc = terminal_result(viewpoint, iteration);

  if(bc == 2) {
    return -1;
  } else if(bc == 3) {
    return -2;
  } else if(bc == 1) {
    return -3;
  }
  
  int action_count = 0;
  int hand_source = -1;
  int f;
  
  if(iteration % 2 == viewpoint) {
    for(int position = 38; position < 46; position++) {
      if(m_locations[position].height == 1) {
	hand_source = position;
	assert(hand_source >= 38 && 46 > hand_source);
	break;
      }
    }
  } else {
    for(int position = 0; position < 8; position++) {
      if(m_locations[position].height == 1) {
	hand_source = position;
	assert(hand_source >= 0 && 8 > hand_source);
	break;
      }
    }
  }

  // This counter spans the placement loop in the existing implementation.
  // Its scope is preserved here; it is not a per-placement counter.
  int generated_move_count = 0;

  for(int loc = 14; loc < 33; loc++){
    if (location_to_object_index[loc] == 99) continue;
    if (m_locations[loc].height >= 1) continue;
    // A zero-offset move is the same no-movement action for any source piece.
    // Emit is at most once for this placement destination.
    f = 0;
    
    for(int loc2 = 14; loc2 < 33; loc2++) {
      if (location_to_object_index[loc2] == 99) continue;
      if (m_locations[loc2].height == 2) continue;
      if (m_locations[loc2].height == 0) continue;
      if (loc2 == loc) continue;
      assert(m_locations[loc2].height == 1);
      
      for(int direction_index = 0; direction_index < 5; direction_index++) {
	int direction_offset = movement_offsets[direction_index];
	assert(loc2 + direction_offset >= 0 && loc2 + direction_offset <= 45);

	// Reject padding and locked destinations. Hand sources 0 and 38 mark the first placement by each player, when board movement is not allowed.
	if(location_to_object_index[loc2 + direction_offset] == 99 || m_locations[loc2 + direction_offset].height == 2
	   || hand_source == 0 || hand_source == 38 || (f == 1 && direction_offset == 0))
	  continue;
	generated_move_count++;
	if(direction_offset == 0) f = 1;
	assert(action_count < 1000);
	actions[action_count++] = { hand_source, loc, loc2, loc2 + direction_offset };
      }
    }
    assert(action_count < 1000);
    if(generated_move_count == 0) actions[action_count++] = { hand_source, loc, 100, 100 };
  }
  assert(action_count < 1000);
  return action_count;
}

// Translate bottom/top piece characters into a physical-board object code.
// U is code 7 here; it is translated to the hand-specific code by get_zdd_id().
int Position::get_object_state_id(const LocationInfo& a) noexcept {
  int ret = -1;
  if(a.pieces[0] == '.' && a.pieces[1] == '.') {
    ret = 0;
  } else if(a.pieces[0] == 'W' && a.pieces[1] == '.') {
    ret = 1;
  } else if(a.pieces[0] == 'B' && a.pieces[1] == '.') {
    ret = 2;
  } else if(a.pieces[0] == 'W' && a.pieces[1] == 'W') {
    ret = 3;
  } else if(a.pieces[0] == 'W' && a.pieces[1] == 'B') {
    ret = 4;
  } else if(a.pieces[0] == 'B' && a.pieces[1] == 'W') {
    ret = 5;
  } else if(a.pieces[0] == 'B' && a.pieces[1] == 'B') {
    ret = 6;
  } else if(a.pieces[0] == 'U' && a.pieces[1] == '.') {
    ret = 7;
  }
  return ret;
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
  for(int i = 0; i < 46; i++) {
    if(get_object_state_id(m_locations[i]) == 0 || location_to_object_index[i] > 31) continue;
    if(get_object_state_id(m_locations[i]) == 1) {
      hidden_white_count += 1;
    } else if(get_object_state_id(m_locations[i]) == 2) {
      hidden_black_count += 1;
    } else if(get_object_state_id(m_locations[i]) == 3) {
      hidden_white_count += 2;
    } else if(get_object_state_id(m_locations[i]) == 4 || get_object_state_id(m_locations[i]) == 5) {
      hidden_black_count += 1;
      hidden_white_count += 1;
    } else if(get_object_state_id(m_locations[i]) == 6) {
      hidden_black_count += 2;
    } else if(get_object_state_id(m_locations[i]) == 7) {
      unknown_piece_count++;
      if(unknown_found == 0) {
	unknown_found = 1;
	first_unknown_location = i;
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
      for(int i = 0; i < 46; i++) {
	if(location_to_object_index[i] > 31) continue;
	assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	assert(0 <= i && i < 46);
	compatible_boards[compatible_configuration_count][i] = get_object_state_id(m_locations[i]);
      }
      compatible_configuration_count++;
    } else {
      if(hidden_black_count == 1) {

	// Hidden slots extend into the first four-slot player-hand group.
	if(first_unknown_location < 42) {
	  for(int i = 0; i < 4; i++) {
	    for(int j = 0; j < 42; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      if(get_object_state_id(m_locations[j]) == 7) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][j] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	      }
	    }
	    for(int j = 0; j < 4; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	} else {
	  for(int i = 0; i < unknown_piece_count; i++) {
	    for(int j = 0; j < first_unknown_location; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	    }
	    for(int j = 0; j < unknown_piece_count; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
	// Place one hidden Black piece in each of the two hand groups.
      } else if(hidden_black_count == 2) {
	for(int k = 0; k < 42 - first_unknown_location; k++) {
	  for(int i = 0; i < 4; i++) {
	    for(int j = 0; j < first_unknown_location; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	    }
	    for(int j = 0; j < 42 - first_unknown_location; j++) {
	      if(j == k) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 1;
	      }
	    }
	    for(int j = 0; j < 4; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 1;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
      } else {
	for(int i = 0; i < 46; i++) {
	  if(location_to_object_index[i] > 31) continue;
	  if(get_object_state_id(m_locations[i]) == 7) {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][i] = 1;
	  } else {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][i] = get_object_state_id(m_locations[i]);
	  }
	}
	compatible_configuration_count++;
      }
    }
  } else {

    // In the final two layers, the compatible configuration is already determined.
    if(iteration >= 14) {
      for(int i = 0; i < 46; i++) {
	if(location_to_object_index[i] > 31) continue;
	assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	compatible_boards[compatible_configuration_count][i] = get_object_state_id(m_locations[i]);
      }
      compatible_configuration_count++;
    } else {
      if(hidden_white_count == 1) {

	// Hidden slots extend into the first four-slot player-hand group.
	if(first_unknown_location < 42) {
	  for(int i = 0; i < 4; i++) {
	    for(int j = 0; j < 42; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      if(get_object_state_id(m_locations[j]) == 7) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][j] = 2;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	      }
	    }
	    for(int j = 0; j < 4; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	} else {
	  for(int i = 0; i < unknown_piece_count; i++) {
	    for(int j = 0; j < first_unknown_location; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	    }
	    for(int j = 0; j < unknown_piece_count; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
	// Symmetric case: place one hidden White piece in each hand group.
      } else if(hidden_white_count == 2) {
	for(int k = 0; k < 42 - first_unknown_location; k++) {
	  for(int i = 0; i < 4; i++) {
	    for(int j = 0; j < first_unknown_location; j++) {
	      if(location_to_object_index[j] > 31) continue;
	      assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	      compatible_boards[compatible_configuration_count][j] = get_object_state_id(m_locations[j]);
	    }
	    for(int j = 0; j < 42 - first_unknown_location; j++) {
	      if(j == k) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + first_unknown_location >= 0 && j + first_unknown_location <= 45);
		compatible_boards[compatible_configuration_count][j + first_unknown_location] = 2;
	      }
	    }
	    for(int j = 0; j < 4; j++) {
	      if(j == i) {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 1;
	      } else {
		assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
		assert(j + 42 >= 0 && j + 42 <= 45);
		compatible_boards[compatible_configuration_count][j + 42] = 2;
	      }
	    }
	    compatible_configuration_count++;
	  }
	}
      } else {
	for(int i = 0; i < 46; i++) {
	  if(location_to_object_index[i] > 31) continue;
	  if(get_object_state_id(m_locations[i]) == 7) {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][i] = 2;
	  } else {
	    assert(0 <= compatible_configuration_count && compatible_configuration_count < 12);
	    compatible_boards[compatible_configuration_count][i] = get_object_state_id(m_locations[i]);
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
  unsigned char before_array[32] = {};
  int before_array_iter = 0;
  for(int j = 0; j < 46; j++) {
    if(location_to_object_index[j] > 31) continue;
    if(j < 38) {
      if(m_locations[j].pieces[0] == board_object_info[0].pieces[0] && m_locations[j].pieces[1] == board_object_info[0].pieces[1]
	 && m_locations[j].height == board_object_info[0].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 0;
      } else if(m_locations[j].pieces[0] == board_object_info[1].pieces[0] && m_locations[j].pieces[1] == board_object_info[1].pieces[1]
		&& m_locations[j].height == board_object_info[1].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 1;
      } else if(m_locations[j].pieces[0] == board_object_info[2].pieces[0] && m_locations[j].pieces[1] == board_object_info[2].pieces[1]
		&& m_locations[j].height == board_object_info[2].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 2;
      } else if(m_locations[j].pieces[0] == board_object_info[3].pieces[0] && m_locations[j].pieces[1] == board_object_info[3].pieces[1]
		&& m_locations[j].height == board_object_info[3].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 3;
      } else if(m_locations[j].pieces[0] == board_object_info[4].pieces[0] && m_locations[j].pieces[1] == board_object_info[4].pieces[1]
		&& m_locations[j].height == board_object_info[4].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 4;
      } else if(m_locations[j].pieces[0] == board_object_info[5].pieces[0] && m_locations[j].pieces[1] == board_object_info[5].pieces[1]
		&& m_locations[j].height == board_object_info[5].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 5;
      } else if(m_locations[j].pieces[0] == board_object_info[6].pieces[0] && m_locations[j].pieces[1] == board_object_info[6].pieces[1]
		&& m_locations[j].height == board_object_info[6].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 6;
      }
      before_array_iter++;
    } else {
      if(m_locations[j].pieces[0] == hand_object_info[0].pieces[0] && m_locations[j].pieces[1] == hand_object_info[0].pieces[1]
	 && m_locations[j].height == hand_object_info[0].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 0;
      } else if(m_locations[j].pieces[0] == hand_object_info[1].pieces[0] && m_locations[j].pieces[1] == hand_object_info[1].pieces[1]
		&& m_locations[j].height == hand_object_info[1].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 1;
      } else if(m_locations[j].pieces[0] == hand_object_info[2].pieces[0] && m_locations[j].pieces[1] == hand_object_info[2].pieces[1]
		&& m_locations[j].height == hand_object_info[2].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 2;
      } else if(m_locations[j].pieces[0] == hand_object_info[3].pieces[0] && m_locations[j].pieces[1] == hand_object_info[3].pieces[1]
		&& m_locations[j].height == hand_object_info[3].height) {
	assert(before_array_iter >= 0 && before_array_iter <= 31);
	before_array[before_array_iter] = 3;
      }
      before_array_iter++;
    }
  }
  return zdd.encode_configuration(before_array, 32);
}

// Legacy movement helper, not the legal-action generator used by current analysis.
// Retained unchanged; its eight-direction loop exceeds the five-element offset table.
// Do not use it as a substitute for generate_legal_actions().
bool Position::has_legacy_white_move() const noexcept {
  for(int loc = 7; loc < 42; loc++){
    if (location_to_object_index[loc] == 99) continue;
    
    if(m_locations[loc].height >= 1 && m_locations[loc].pieces[m_locations[loc].height - 1] == 'W') {
      if(loc >= 37) return true;
      for(int direction_index = 0; direction_index < 8; direction_index++) {
	int direction_offset = movement_offsets[direction_index];
	if(location_to_object_index[loc + direction_offset] == 99 || m_locations[loc + direction_offset].height == 3) continue;
	return true;
	assert(m_locations[loc].pieces[m_locations[loc].height - 1] == 'W');
      }
    }
  }
  return false;
}

// Flood-fill orthogonally connected top pieces of color z using board coordinates.
// m_component_visited prevents double counting; reset it before an independent search.
// This helper modifies only the component-search workspace.
int Position::count_connected_pieces(int x, int y, int z) noexcept {
  assert(x >= -1 && x <= 4);
  assert(y >= -1 && y <= 4);
  assert(z == 'W' || z == 'B');
  if(x == -1 || x == 4 || y == -1 || y == 4) return 0;
  int locid = 14 + x + 5 * y;
  assert(locid >= 0 && locid <= 45);
  assert(x + 4 * y >= 0 && x + 4 * y <= 15);
  if(m_locations[locid].pieces[0] == '.') return 0;
  assert(m_locations[locid].height - 1 >= 0 && m_locations[locid].height - 1 <= 1);
  if(m_locations[locid].pieces[m_locations[locid].height - 1] != z) return 0;
  if(m_component_visited[x + 4 * y] == 1) return 0;
  m_component_visited[x + 4 * y] = 1;
  return 1 + count_connected_pieces(x + 1, y, z) + count_connected_pieces(x, y + 1, z) + count_connected_pieces(x - 1, y, z) + count_connected_pieces(x, y - 1, z);
}

// Check components touching a or b (internal location indices).
// Return 1 for White, 2 for Black, or 0 if neither checked component has size >= 4.
// This is a local component helper, not a viewpoint-relative terminal test.
int Position::check_placement_component(int a, int b) noexcept {
  int result;
  for(int k = 0; k < 16; k++) m_component_visited[k] = 0;
  if(a == 100 || b == 100) return 0;
  
  result = count_connected_pieces((a - 14) % 5, (a - 14) / 5, m_locations[a].pieces[m_locations[a].height - 1]);
  if(result >= 4) {
    if(m_locations[a].pieces[m_locations[a].height - 1] == 'W') {
      return 1;
    } else if(m_locations[a].pieces[m_locations[a].height - 1] == 'B') {
      return 2;
    }
  } else {
    for(int k = 0; k < 16; k++) m_component_visited[k] = 0;
  }
  result = count_connected_pieces((b - 14) % 5, (b - 14) / 5, m_locations[b].pieces[m_locations[b].height - 1]);
  if(result >= 4) {
    if(m_locations[b].pieces[m_locations[b].height - 1] == 'W') {
      return 1;
    } else if(m_locations[b].pieces[m_locations[b].height - 1] == 'B') {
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
  int i, j;
  int result1, result2;
  int white_component_found = 0;
  int black_component_found = 0;
  
  for(int k = 0; k < 16; k++) m_component_visited[k] = 0;
  for(i = 0; i < 4; i++) {
    for(j = 0; j < 4; j++) {
      assert(14 + j + 5 * i >= 0 && 14 + j + 5 * i <= 45);
      if(m_locations[14 + j + 5 * i].height == 0) {
	continue;
      }
      if(m_component_visited[j + 4 * i] == 1) continue;
      assert(14 + j + 5 * i >= 0 && 14 + j + 5 * i <= 45);
      result1 = count_connected_pieces(j, i, m_locations[14 + j + 5 * i].pieces[m_locations[14 + j + 5 * i].height - 1]);
      if(result1 >= 4 && m_locations[14 + j + 5 * i].pieces[m_locations[14 + j + 5 * i].height - 1] == 'W') {
	white_component_found = 1;
      } else if(result1 >= 4 && m_locations[14 + j + 5 * i].pieces[m_locations[14 + j + 5 * i].height - 1] == 'B') {
	black_component_found = 1;
      }
      if(white_component_found == 1 && black_component_found == 1) break;
    }
  }
  if(viewpoint == 0) {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) result2 = 2;
      else result2 = 3;
    } else if(white_component_found == 1 && black_component_found == 0) {
      result2 = 2;
    } else if(white_component_found == 0 && black_component_found == 1) {
      result2 = 3;
    } else {
      return 0;
    }
  } else {
    if(white_component_found == 1 && black_component_found == 1) {
      if(iteration % 2 == 0) result2 = 3;
      else result2 = 2;
    } else if(white_component_found == 1 && black_component_found == 0) {
      result2 = 3;
    } else if(white_component_found == 0 && black_component_found == 1) {
      result2 = 2;
    } else {
      result2 = 0;
    }
  }
  
  return result2;
}

// Test the two final hand slots only; this is not a scan of every hand slot.
bool Position::are_hand_endpoints_empty() noexcept {
  if(m_locations[7].pieces[0] == '.' && m_locations[45].pieces[0] == '.') return true;
  else return false;
}

// Legacy consistency checker, not used by the current analysis.
// Its ranges and empty-slot indexing need review before use with the current representation.
bool Position::check_legacy_configuration() noexcept {
  int nw = 0;
  int nb = 0;
  int nw_set1 = 0, nw_set2 = 0, nw_set3 = 0, nw_set4 = 0;
  int nb_set1 = 0, nb_set2 = 0, nb_set3 = 0, nb_set4 = 0;
  int f = 0;
  
  for(int i = 0; i < 8; i++) {
    if(m_locations[i].height == 0 && (m_locations[i].pieces[0] != '.' || m_locations[i].pieces[1] != '.')) return false;
    if(f == 1 && m_locations[i].pieces[m_locations[i].height - 1] == '.') return false;
    if(m_locations[i].height >= 1) {
      f = 1;
      if(m_locations[i].height >= 2) return false;
      if(m_locations[i].pieces[m_locations[i].height - 1] == 'W') {
	if(i < 4) nw_set1++;
	else nw_set2++;
	nw++;
	if(nw_set1 >= 2 || nw_set2 >= 2) return false;
      } else if(m_locations[i].pieces[m_locations[i].height - 1] == 'B') {
	if(i < 4) nb_set1++;
	else nb_set2++;
	nb++;
	if(nb_set1 >= 4 || nb_set2 >= 4) return false;
      }
    }
  }
  f = 0;
  for(int i = 8; i < 16; i++) {
    if(m_locations[i].height == 0 && (m_locations[i].pieces[0] != '.' || m_locations[i].pieces[1] != '.')) return false;
    if(f == 1 && m_locations[i].pieces[m_locations[i].height - 1] == '.') return false;
    if(m_locations[i].height >= 1) {
      f = 1;
      if(m_locations[i].height >= 2) return false;
      if(m_locations[i].pieces[m_locations[i].height - 1] == 'W') {
	if(i < 12) nw_set3++;
	else nw_set4++;
	nw++;
	if(nw_set3 >= 4 || nw_set4 >= 4) return false;
      } else if(m_locations[i].pieces[m_locations[i].height - 1] == 'B') {
	if(i < 12) nb_set3++;
	else nb_set4++;
	nb++;
	if(nb_set3 >= 2 || nb_set4 >= 2) return false;
      }
    }
  }

  if(nw >= 9 || nb >= 9) return false;
  if(nw_set1 + nw_set2 + nb_set1 + nb_set2 < nw_set3 + nw_set4 + nb_set3 + nb_set4) return false;
  if(nw_set1 + nw_set2 + nb_set1 + nb_set2 > nw_set3 + nw_set4 + nb_set3 + nb_set4 + 1) return false;
  
  for(int i = 22; i < 41; i++) {
    if(location_to_object_index[i] == 99) continue;
    if(m_locations[i].height == 0 && (m_locations[i].pieces[0] != '.' || m_locations[i].pieces[1] != '.')) return false;
    if(m_locations[i].height >= 1) {
      if(m_locations[i].pieces[0] == '.') return false;
      if(m_locations[i].height >= 3) return false;
      if(m_locations[i].pieces[0] == 'W') nw++;
      if(m_locations[i].pieces[1] == 'W') nw++;
      if(m_locations[i].pieces[0] == 'B') nb++;
      if(m_locations[i].pieces[1] == 'B') nb++;
      if(nw >= 9 || nb >= 9) return false;
    }
  }

  if(nw + nb != 16) return false;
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
  
  for(int k = 0; k < 16; k++) m_component_visited[k] = 0;    
  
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
      for(int k = 0; k < 16; k++) m_component_visited[k] = 0;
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
	  int fourafter2 =
	    count_connected_pieces((action.move_destination - 14) % 5, (action.move_destination - 14) / 5,
				   m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]);
	  if(fourafter2 >= 4 && placed_color != m_locations[action.move_destination].pieces[m_locations[action.move_destination].height - 1]) {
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
	  for(int k = 0; k < 16; k++) m_component_visited[k] = 0;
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

      const int loc = 14 + 5 * row + col;
      if(m_locations[loc].pieces[1] == '.') {
	continue;
      }

      if(m_locations[loc].pieces[0] == 'W') {
	white_count++;
      }
      else if(m_locations[loc].pieces[0] == 'B') {
	black_count++;
      }
      else {
	assert(false);
      }
    }
  }
}
