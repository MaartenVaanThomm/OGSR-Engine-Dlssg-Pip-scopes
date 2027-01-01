    -- Private OGSR-only location fixture by GPT-6.3 Astra (Codex)
    if get_console():get_integer("immersion_route_capture") == 1 then
        self.parity_index = (self.parity_index or -1) + 1
        local i = self.parity_index
        local function place(x,y,z,angle)
            db.actor:set_actor_position(vector():set(x,y,z),true)
            db.actor:set_actor_direction(angle)
        end
        if i==180 or i==200 then level.send_event_key_press(DIK_keys.DIK_I)
        elseif i==182 or i==202 then level.send_event_key_release(DIK_keys.DIK_I)
        elseif i==225 then place(-255.94,-22.64,-131.824,0.217)
        elseif i==255 then place(-252.545,-19.58,-127.69,1.754)
        elseif i==285 then place(-249.514,-19.53,-129.035,-2.61)
        elseif i==315 then place(-246.196,-19.54,-131.588,-2.33)
        elseif i>=326 and i<333 then level.send_event_key_hold(DIK_keys.DIK_DOWN)
        elseif i>=340 and i<361 then level.send_event_key_hold(DIK_keys.DIK_LEFT)
        end
    end
