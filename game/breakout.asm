# Breakout-style game. One entry into frame per 50 ms tick.
# x grows rightward and y grows downward.

.equ TITLE 0
.equ SERVE 1
.equ PLAY 2
.equ WON 3
.equ LOST 4
.equ LEFT 0
.equ RIGHT 1
.equ START 2

.equ STATE 0
.equ PADDLE_X 1
.equ BALL_X 2
.equ BALL_Y 3
.equ DX 4
.equ DY 5
.equ LIVES 6
.equ SCORE 7
.equ REMAINING 8
.equ TARGET_X 9
.equ TARGET_Y 10
.equ BRICK_INDEX 11
.equ BRICK_ROW 12
.equ X 13
.equ Y 14
.equ END_X 15
.equ COLOR 16
.equ BRICK_BASE 32
.equ BRICK_END 68

.equ PADDLE_Y 22
.equ PADDLE_WIDTH 7
.equ PADDLE_MAX_X 32
.equ PADDLE_CENTER 3
.equ BALL_DOCK_Y 21
.equ FIELD_MIN_X 1
.equ FIELD_MAX_X 38
.equ FIELD_MIN_Y 3
.equ TOP_WALL_Y 2
.equ RIGHT_WALL_X 39
.equ BRICK_X 3
.equ BRICK_Y 5
.equ BRICK_COLS 9
.equ BRICK_ROWS 4
.equ BRICK_COUNT 36
.equ BRICK_PITCH 4
.equ BRICK_WIDTH 3
.equ BRICK_LAST_X 37
.equ BRICK_LAST_Y 8

    CALL reset_game
    PUSH TITLE
    STORE STATE

frame:
    LOAD STATE
    PUSH SERVE
    EQ
    JZ check_play
    CALL move_paddle
    CALL dock_ball
    BTN START
    JZ render
    PUSH PLAY
    STORE STATE
    JMP render

check_play:
    LOAD STATE
    PUSH PLAY
    EQ
    JZ check_restart
    CALL move_paddle
    CALL move_ball
    JMP render

check_restart:
    BTN START
    JZ render
    CALL reset_game

render:
    CALL draw_frame
    YIELD
    JMP frame

reset_game:
    PUSH SERVE
    STORE STATE
    PUSH 17
    STORE PADDLE_X
    PUSH 3
    STORE LIVES
    PUSH 0
    STORE SCORE
    PUSH BRICK_COUNT
    STORE REMAINING
    PUSH BRICK_BASE
    STORE BRICK_INDEX
reset_brick:
    LOAD BRICK_INDEX
    PUSH 1
    SET
    LOAD BRICK_INDEX
    PUSH 1
    ADD
    DUP
    STORE BRICK_INDEX
    PUSH BRICK_END
    LT
    JNZ reset_brick
    CALL dock_ball
    RET

move_paddle:
    BTN RIGHT
    BTN LEFT
    SUB
    LOAD PADDLE_X
    ADD
    DUP
    PUSH FIELD_MIN_X
    LT
    JZ clamp_right
    DROP
    PUSH FIELD_MIN_X
clamp_right:
    DUP
    PUSH PADDLE_MAX_X
    GT
    JZ save_paddle
    DROP
    PUSH PADDLE_MAX_X
save_paddle:
    STORE PADDLE_X
    RET

dock_ball:
    LOAD PADDLE_X
    PUSH PADDLE_CENTER
    ADD
    STORE BALL_X
    PUSH BALL_DOCK_Y
    STORE BALL_Y
    PUSH 1
    STORE DX
    PUSH -1
    STORE DY
    RET

# Resolve the horizontal step first, then the vertical step at the new x.
# A collision reverses its component and cancels that axis's movement.
move_ball:
    LOAD BALL_X
    LOAD DX
    ADD
    STORE TARGET_X
    LOAD BALL_Y
    STORE TARGET_Y
    LOAD TARGET_X
    PUSH FIELD_MIN_X
    LT
    JNZ bounce_x
    LOAD TARGET_X
    PUSH FIELD_MAX_X
    GT
    JNZ bounce_x
    CALL hit_brick
    JNZ bounce_x
    LOAD TARGET_X
    STORE BALL_X
    JMP step_y
bounce_x:
    PUSH 0
    LOAD DX
    SUB
    STORE DX

step_y:
    LOAD REMAINING
    JZ win_game
    LOAD BALL_X
    STORE TARGET_X
    LOAD BALL_Y
    LOAD DY
    ADD
    STORE TARGET_Y
    LOAD TARGET_Y
    PUSH FIELD_MIN_Y
    LT
    JNZ bounce_y
    LOAD TARGET_Y
    PUSH PADDLE_Y
    EQ
    JNZ check_paddle
    CALL hit_brick
    JNZ bounce_y
    LOAD TARGET_Y
    STORE BALL_Y
    RET

check_paddle:
    LOAD BALL_X
    LOAD PADDLE_X
    SUB
    DUP
    PUSH 0
    LT
    JNZ miss_paddle
    DUP
    PUSH PADDLE_WIDTH
    LT
    JZ miss_paddle
    PUSH PADDLE_CENTER
    SUB
    DUP
    JZ hit_center
    PUSH 0
    LT
    JNZ aim_left
    PUSH 1
    STORE DX
    JMP bounce_y
aim_left:
    PUSH -1
    STORE DX
    JMP bounce_y
hit_center:
    DROP
bounce_y:
    PUSH 0
    LOAD DY
    SUB
    STORE DY
    LOAD REMAINING
    JZ win_game
    RET

miss_paddle:
    DROP
    LOAD LIVES
    PUSH 1
    SUB
    DUP
    STORE LIVES
    JZ lose_game
    PUSH SERVE
    STORE STATE
    CALL dock_ball
    RET
lose_game:
    PUSH LOST
    STORE STATE
    CALL dock_ball
    RET
win_game:
    PUSH WON
    STORE STATE
    RET

# TARGET_X/TARGET_Y -> 1 for a destroyed brick, 0 otherwise.
hit_brick:
    LOAD TARGET_Y
    PUSH BRICK_Y
    LT
    JNZ no_brick
    LOAD TARGET_Y
    PUSH BRICK_LAST_Y
    GT
    JNZ no_brick
    LOAD TARGET_X
    PUSH BRICK_X
    LT
    JNZ no_brick
    LOAD TARGET_X
    PUSH BRICK_LAST_X
    GT
    JNZ no_brick
    LOAD TARGET_X
    PUSH BRICK_X
    SUB
    DUP
    PUSH BRICK_PITCH
    MOD
    PUSH BRICK_WIDTH
    EQ
    JNZ brick_gap
    PUSH BRICK_PITCH
    DIV
    LOAD TARGET_Y
    PUSH BRICK_Y
    SUB
    DUP
    STORE BRICK_ROW
    PUSH BRICK_COLS
    MUL
    ADD
    PUSH BRICK_BASE
    ADD
    DUP
    STORE BRICK_INDEX
    GET
    JZ no_brick
    LOAD BRICK_INDEX
    PUSH 0
    SET
    LOAD REMAINING
    PUSH 1
    SUB
    STORE REMAINING
    PUSH BRICK_ROWS
    LOAD BRICK_ROW
    SUB
    PUSH 10
    MUL
    LOAD SCORE
    ADD
    STORE SCORE
    PUSH 1
    RET
brick_gap:
    DROP
no_brick:
    PUSH 0
    RET

draw_frame:
    PUSH 7
    CLEAR
    CALL draw_hud
    CALL draw_walls
    CALL draw_bricks
    CALL draw_paddle
    LOAD BALL_X
    LOAD BALL_Y
    PUSH 111
    PUSH 15
    PUT
    CALL draw_message
    RET

draw_hud:
    TEXT 1 0 15 "BREAKOUT"
    TEXT 14 0 7 "SCORE"
    PUSH 20
    PUSH 0
    LOAD SCORE
    PUSH 100
    DIV
    PUSH 48
    ADD
    PUSH 15
    PUT
    PUSH 21
    PUSH 0
    LOAD SCORE
    PUSH 10
    DIV
    PUSH 10
    MOD
    PUSH 48
    ADD
    PUSH 15
    PUT
    PUSH 22
    PUSH 0
    LOAD SCORE
    PUSH 10
    MOD
    PUSH 48
    ADD
    PUSH 15
    PUT
    TEXT 30 0 7 "LIVES"
    PUSH 36
    PUSH 0
    LOAD LIVES
    PUSH 48
    ADD
    PUSH 15
    PUT
    TEXT 4 24 7 "LEFT/RIGHT MOVE   START SERVES"
    RET

draw_walls:
    PUSH 0
    STORE X
draw_top:
    LOAD X
    PUSH TOP_WALL_Y
    PUSH 45
    PUSH 8
    PUT
    LOAD X
    PUSH 1
    ADD
    DUP
    STORE X
    PUSH RIGHT_WALL_X
    GT
    JZ draw_top
    PUSH FIELD_MIN_Y
    STORE Y
draw_sides:
    PUSH 0
    LOAD Y
    PUSH 124
    PUSH 8
    PUT
    PUSH RIGHT_WALL_X
    LOAD Y
    PUSH 124
    PUSH 8
    PUT
    LOAD Y
    PUSH 1
    ADD
    DUP
    STORE Y
    PUSH 24
    LT
    JNZ draw_sides
    RET

draw_bricks:
    PUSH 0
    STORE BRICK_INDEX
draw_next_brick:
    LOAD BRICK_INDEX
    PUSH BRICK_BASE
    ADD
    GET
    JZ advance_brick
    LOAD BRICK_INDEX
    PUSH BRICK_COLS
    DIV
    DUP
    PUSH BRICK_Y
    ADD
    STORE Y
    PUSH 9
    ADD
    STORE COLOR
    LOAD BRICK_INDEX
    PUSH BRICK_COLS
    MOD
    PUSH BRICK_PITCH
    MUL
    PUSH BRICK_X
    ADD
    DUP
    STORE X
    PUSH BRICK_WIDTH
    ADD
    STORE END_X
draw_brick_cell:
    LOAD X
    LOAD Y
    PUSH 35
    LOAD COLOR
    PUT
    LOAD X
    PUSH 1
    ADD
    DUP
    STORE X
    LOAD END_X
    LT
    JNZ draw_brick_cell
advance_brick:
    LOAD BRICK_INDEX
    PUSH 1
    ADD
    DUP
    STORE BRICK_INDEX
    PUSH BRICK_COUNT
    LT
    JNZ draw_next_brick
    RET

draw_paddle:
    LOAD PADDLE_X
    DUP
    STORE X
    PUSH PADDLE_WIDTH
    ADD
    STORE END_X
draw_paddle_cell:
    LOAD X
    PUSH PADDLE_Y
    PUSH 61
    PUSH 11
    PUT
    LOAD X
    PUSH 1
    ADD
    DUP
    STORE X
    LOAD END_X
    LT
    JNZ draw_paddle_cell
    RET

draw_message:
    LOAD STATE
    PUSH TITLE
    EQ
    JZ message_serve
    TEXT 12 13 14 "B R E A K O U T"
    TEXT 14 15 15 "PRESS START"
    RET
message_serve:
    LOAD STATE
    PUSH SERVE
    EQ
    JZ message_won
    TEXT 10 15 15 "PRESS START TO SERVE"
    RET
message_won:
    LOAD STATE
    PUSH WON
    EQ
    JZ message_lost
    TEXT 11 13 10 "ALL BRICKS CLEARED"
    JMP message_restart
message_lost:
    LOAD STATE
    PUSH LOST
    EQ
    JZ message_done
    TEXT 15 13 12 "GAME OVER"
message_restart:
    TEXT 9 15 15 "PRESS START TO RESTART"
message_done:
    RET
