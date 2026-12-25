#pragma once

/// <summary>
/// Says <paramref name="text"/> in a message box, as a save says what it couldn't write or warns of; says nothing while
/// a <see cref="QuietSave"/> lives.
/// </summary>
void SayOfSave(const CString& text);

/// <summary>While it lives, a save says nothing (<see cref="SayOfSave"/>): the recovery copy's.</summary>
class QuietSave
{
public:
    QuietSave();
    ~QuietSave();
    QuietSave(const QuietSave&) = delete;
    QuietSave& operator=(const QuietSave&) = delete;
};
