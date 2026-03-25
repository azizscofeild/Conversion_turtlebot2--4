#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>

#include "geometry_msgs/msg/twist.hpp"
#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/laser_scan.hpp"

class SimpleTB2Nav : public rclcpp::Node
{
public:
  SimpleTB2Nav()
  : Node("simple_tb2_nav")
  {
    declare_parameter("scan_topic", "/scan");
    declare_parameter("cmd_vel_topic", "/cmd_vel");

    declare_parameter("safe_distance", 0.60);
    declare_parameter("critical_distance", 0.30);

    declare_parameter("linear_speed", 0.2);
    declare_parameter("turn_speed", 0.5);
    declare_parameter("reverse_speed", -0.08);

    declare_parameter("front_half_width_deg", 20.0);
    declare_parameter("front_side_width_deg", 35.0);
    declare_parameter("side_width_deg", 40.0);

    scan_topic_ = get_parameter("scan_topic").as_string();
    cmd_vel_topic_ = get_parameter("cmd_vel_topic").as_string();

    safe_distance_ = get_parameter("safe_distance").as_double();
    critical_distance_ = get_parameter("critical_distance").as_double();

    linear_speed_ = get_parameter("linear_speed").as_double();
    turn_speed_ = get_parameter("turn_speed").as_double();
    reverse_speed_ = get_parameter("reverse_speed").as_double();

    front_half_width_rad_ =
      deg2rad(get_parameter("front_half_width_deg").as_double());
    front_side_width_rad_ =
      deg2rad(get_parameter("front_side_width_deg").as_double());
    side_width_rad_ =
      deg2rad(get_parameter("side_width_deg").as_double());

    cmd_pub_ = create_publisher<geometry_msgs::msg::Twist>(cmd_vel_topic_, 10);

    scan_sub_ = create_subscription<sensor_msgs::msg::LaserScan>(
      scan_topic_,
      rclcpp::SensorDataQoS(),
      std::bind(&SimpleTB2Nav::scanCallback, this, std::placeholders::_1));

    RCLCPP_INFO(get_logger(), "simple_tb2_nav démarre");
    RCLCPP_INFO(get_logger(), "scan_topic    : %s", scan_topic_.c_str());
    RCLCPP_INFO(get_logger(), "cmd_vel_topic : %s", cmd_vel_topic_.c_str());
  }

private:
  double deg2rad(double deg) const
  {
    return deg * M_PI / 180.0;
  }

  double normalizeAngle(double a) const
  {
    while (a > M_PI) {
      a -= 2.0 * M_PI;
    }
    while (a < -M_PI) {
      a += 2.0 * M_PI;
    }
    return a;
  }

  bool angleInSector(double angle, double center, double half_width) const
  {
    double diff = normalizeAngle(angle - center);
    return std::abs(diff) <= half_width;
  }

  double getMinRangeInSector(
    const sensor_msgs::msg::LaserScan & scan,
    double center_angle,
    double half_width)
  {
    double min_range = std::numeric_limits<double>::infinity();

    for (size_t i = 0; i < scan.ranges.size(); ++i) {
      double angle = scan.angle_min + static_cast<double>(i) * scan.angle_increment;
      angle = normalizeAngle(angle);

      if (!angleInSector(angle, center_angle, half_width)) {
        continue;
      }

      double r = scan.ranges[i];

      if (std::isnan(r) || std::isinf(r)) {
        continue;
      }

      if (r < scan.range_min || r > scan.range_max) {
        continue;
      }

      min_range = std::min(min_range, r);
    }

    return min_range;
  }

  double getMeanRangeInSector(
    const sensor_msgs::msg::LaserScan & scan,
    double center_angle,
    double half_width)
  {
    double sum = 0.0;
    int count = 0;

    for (size_t i = 0; i < scan.ranges.size(); ++i) {
      double angle = scan.angle_min + static_cast<double>(i) * scan.angle_increment;
      angle = normalizeAngle(angle);

      if (!angleInSector(angle, center_angle, half_width)) {
        continue;
      }

      double r = scan.ranges[i];

      if (std::isnan(r) || std::isinf(r)) {
        continue;
      }

      if (r < scan.range_min || r > scan.range_max) {
        continue;
      }

      sum += r;
      count++;
    }

    if (count == 0) {
      return 0.0;
    }
    return sum / static_cast<double>(count);
  }

  void publishStop()
  {
    geometry_msgs::msg::Twist cmd;
    cmd.linear.x = 0.0;
    cmd.angular.z = 0.0;
    cmd_pub_->publish(cmd);
  }

  void scanCallback(const sensor_msgs::msg::LaserScan::SharedPtr msg)
  {
    if (msg->ranges.empty()) {
      publishStop();
      return;
    }

    // Conventions ROS standard :
    // 0 rad = devant
    // +pi/2 = gauche
    // -pi/2 = droite
    // pi ou -pi = arrière

    const double front = getMinRangeInSector(*msg, 0.0, front_half_width_rad_);
    const double front_left =
      getMinRangeInSector(*msg, M_PI / 4.0, front_side_width_rad_);
    const double front_right =
      getMinRangeInSector(*msg, -M_PI / 4.0, front_side_width_rad_);
    const double left =
      getMeanRangeInSector(*msg, M_PI / 2.0, side_width_rad_);
    const double right =
      getMeanRangeInSector(*msg, -M_PI / 2.0, side_width_rad_);

    geometry_msgs::msg::Twist cmd;

    // Cas 1 : obstacle très proche devant
    if (front < critical_distance_) {
      cmd.linear.x = reverse_speed_;

      // Tourner vers le côté le plus ouvert
      if (left >= right) {
        cmd.angular.z = turn_speed_;
      } else {
        cmd.angular.z = -turn_speed_;
      }

      RCLCPP_INFO_THROTTLE(
        get_logger(), *get_clock(), 1000,
        "Obstacle critique devant: front=%.2f left=%.2f right=%.2f",
        front, left, right);
    }
    // Cas 2 : obstacle devant, mais pas critique
    else if (front < safe_distance_) {
      cmd.linear.x = 0.0;

      // Comparer les zones avant-gauche / avant-droite et les côtés
      double score_left = 0.6 * front_left + 0.4 * left;
      double score_right = 0.6 * front_right + 0.4 * right;

      if (score_left >= score_right) {
        cmd.angular.z = turn_speed_;
      } else {
        cmd.angular.z = -turn_speed_;
      }

      RCLCPP_INFO_THROTTLE(
        get_logger(), *get_clock(), 1000,
        "Obstacle devant: front=%.2f fl=%.2f fr=%.2f l=%.2f r=%.2f",
        front, front_left, front_right, left, right);
    }
    // Cas 3 : libre devant
    else {
      cmd.linear.x = linear_speed_;

      // Petite correction de direction si un côté est beaucoup plus serré
      if (front_left < safe_distance_ * 0.8) {
        cmd.angular.z = -0.25;
      } else if (front_right < safe_distance_ * 0.8) {
        cmd.angular.z = 0.25;
      } else {
        cmd.angular.z = 0.0;
      }
    }

    cmd_pub_->publish(cmd);
  }

  rclcpp::Subscription<sensor_msgs::msg::LaserScan>::SharedPtr scan_sub_;
  rclcpp::Publisher<geometry_msgs::msg::Twist>::SharedPtr cmd_pub_;

  std::string scan_topic_;
  std::string cmd_vel_topic_;

  double safe_distance_;
  double critical_distance_;
  double linear_speed_;
  double turn_speed_;
  double reverse_speed_;

  double front_half_width_rad_;
  double front_side_width_rad_;
  double side_width_rad_;
};

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  rclcpp::spin(std::make_shared<SimpleTB2Nav>());
  rclcpp::shutdown();
  return 0;
}
