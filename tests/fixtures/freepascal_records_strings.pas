program records_strings;
type
  Color = (Red, Green, Blue);
  Inner = record
    y: integer;
  end;
  Outer = record
    x: integer;
    b: Inner;
    case kind: integer of
      1: (iv: integer);
      2: (rv: real);
  end;
var
  o: Outer;
  c: Color;
  s: string;
  n, code: integer;
begin
  o.x := 10;
  o.kind := 1;
  o.iv := 42;
  with o, o.b do y := 20;
  c := Succ(Red);
  Str(42, s);
  Val('99', n, code);
  Delete(s, 1, 1);
  Insert('7', s, 1);
  writeln(o.x, ' ', o.b.y, ' ', o.iv, ' ', Ord(Low(Color)), ' ', Ord(High(Color)), ' ', Ord(c), ' ', s, ' ', n, ' ', code);
end.
